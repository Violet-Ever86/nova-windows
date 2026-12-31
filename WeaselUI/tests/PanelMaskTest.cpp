// Exercise a real hidden popup without changing the user's theme or focus.
#include <NovaTheme.h>
#include "../SkinRetention.h"
#include <NovaThemeChange.h>
#include <WeaselUI.h>
#include <windowsx.h>

#include <cstdio>
#include <stdexcept>

namespace fs = std::filesystem;
#define REQUIRE(x)                  \
  do {                              \
    if (!(x))                       \
      throw std::runtime_error(#x); \
  } while (0)

namespace {
const auto kPanelDpi = DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2;

struct PanelDpiScope {
  DPI_AWARENESS_CONTEXT previous = nullptr;

  PanelDpiScope() {
    // The process default may already be fixed before wmain. Only the
    // thread that creates and probes the popup needs to use PMv2.
    if (AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(), kPanelDpi))
      return;
    previous = SetThreadDpiAwarenessContext(kPanelDpi);
    if (!previous) {
      const DWORD error = GetLastError();
      fprintf(stderr, "SetThreadDpiAwarenessContext failed: %lu\n", error);
      throw std::runtime_error("cannot enter PMv2");
    }
  }

  ~PanelDpiScope() {
    if (previous)
      SetThreadDpiAwarenessContext(previous);
  }
};

RECT Bounds(HWND window) {
  RECT rect{};
  REQUIRE(GetWindowRect(window, &rect));
  return rect;
}

void CheckRetention() {
  using Policy = weasel::SkinRetention;
  using Step = Policy::Step;
  Policy p;
  p.Start(100, true);
  REQUIRE(p.Next() == 300100);
  p.Start(200, false);
  p.Start(1000, false);
  REQUIRE(p.Next() == 30200 && p.Poll(30199, false) == Step::Wait);
  REQUIRE(p.Poll(30200, false) == Step::TrimDevice && p.Trimmed());
  REQUIRE(p.Next() == 300100 && p.Poll(30201, false) == Step::Wait);
  p.Start(50000, true);
  REQUIRE(!p.Trimmed() && p.Next() == 300100);
  REQUIRE(p.Poll(300100, false) == Step::Hibernate);
  p.End();
  p.Start(400000, false);
  REQUIRE(p.Poll(400001, true) == Step::Hibernate);
  p.Start(420000, true);
  REQUIRE(p.Poll(430000, false) == Step::Wait);
}

void CheckPreload(const fs::path& theme) {
  weasel::UI ui;
  ui.InServer() = true;
  REQUIRE(ui.Create(nullptr));
  const HWND window = ui.hwnd();
  const unsigned jobs = nova_theme::submissions;
  nova_theme::panel_skin.clear();
  SendMessageW(window, weasel::UI::kInputFocus, TRUE, 0);
  REQUIRE(nova_theme::submissions == jobs);
  auto job = std::make_shared<nova_theme::Request>(nova_theme::component);
  nova_theme::next = job;
  nova_theme::panel_skin = theme;
  SendMessageW(window, nova_theme::kThemeChanged, 0, 0);
  REQUIRE(WaitForSingleObject(job->entered, nova_theme::kTimeout) == WAIT_OBJECT_0);
  SendMessageW(window, weasel::UI::kInputFocus, TRUE, 0);
  REQUIRE(!IsWindowVisible(window) && nova_theme::submissions == jobs + 1);
  REQUIRE(SetEvent(job->proceed));
  REQUIRE(WaitForSingleObject(job->finished, nova_theme::kTimeout) == WAIT_OBJECT_0);
  MSG message{};
  REQUIRE(PeekMessageW(&message, window, WM_APP + 3, WM_APP + 3, PM_REMOVE));
  DispatchMessageW(&message);
  REQUIRE(!IsWindowVisible(window));
  auto& ctx = ui.ctx();
  ctx.nova.on = true;
  ctx.nova.input = ctx.preedit.str = L"deng";
  ctx.cinfo.candies = {weasel::Text(L"灯")};
  ui.status().composing = true;
  ui.UpdateInputPosition({150, 200, 151, 216});
  ui.Refresh();
  REQUIRE(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED);
  ui.status().composing = false;
  ui.Hide();
  SendMessageW(window, weasel::UI::kInputFocus, FALSE, 0);
  Sleep(1050);
  SendMessageW(window, WM_TIMER, 20261216, 0);
  SendMessageW(window, weasel::UI::kInputFocus, TRUE, 0);
  ui.status().composing = true;
  ui.Refresh();
  REQUIRE(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED);
  REQUIRE(!IsWindowVisible(window) && nova_theme::submissions == jobs + 1);
  ui.Destroy(true);
  nova_theme::panel_skin.clear();
  puts("Focus preload, warm reopen, memory pressure and retention deadlines passed.");
}

void CheckPanel(bool server, bool upward, const fs::path& theme) {
  weasel::UI ui;
  ui.InServer() = server;
  ui.status().composing = true;
  auto& ctx = ui.ctx();
  ctx.nova.on = true;
  ctx.nova.input = ctx.preedit.str = L"deng";
  ctx.cinfo.candies = {weasel::Text(L"灯"), weasel::Text(L"等")};
  REQUIRE(ui.Create(nullptr));
  const HWND window = ui.hwnd();
  REQUIRE(AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(window),
                                       kPanelDpi));
  auto layered = [&] {
    return (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED) != 0;
  };
  RECT work{};
  REQUIRE(SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0));
  const LONG x = work.left + 100, y = upward ? work.bottom - 70 : work.top + 50;
  ui.UpdateInputPosition({x, y, x + 1, y + 16});
  nova_theme::panel_skin.clear();
  ui.Refresh();
  const RECT initial = Bounds(window);
  REQUIRE(initial.right > initial.left && initial.bottom > initial.top);
  REQUIRE(!layered() && !IsWindowVisible(window));
  nova_theme::refresh_requested = false;
  SendMessageW(window, nova_theme::kThemeChanged, 0, 0);
  REQUIRE(nova_theme::refresh_requested && !IsWindowVisible(window));
  for (int i = 0; i < 2; i++) {
    auto job = std::make_shared<nova_theme::Request>(nova_theme::component);
    nova_theme::next = job;
    nova_theme::panel_skin = theme;
    ui.Refresh();
    REQUIRE(WaitForSingleObject(job->entered, nova_theme::kTimeout) ==
            WAIT_OBJECT_0);
    REQUIRE(!layered());
    REQUIRE(SetEvent(job->proceed));
    REQUIRE(WaitForSingleObject(job->finished, nova_theme::kTimeout) ==
            WAIT_OBJECT_0);
    REQUIRE(!job->timed_out);
    // A hidden panel consumes a ready image on its next layout.
    ui.Refresh();
    const RECT expanded = Bounds(window);
    REQUIRE(layered() && expanded.left < initial.left &&
            expanded.top < initial.top);
    for (int j = 0; j < 6; ++j) {
      ctx.cinfo.candies[0].str = j % 2 ? L"灯" : L"测试很长的候选文字以超过固定最小宽度";
      ui.Refresh();
      const RECT outer = Bounds(window);
      REQUIRE(layered() && !IsWindowVisible(window));
      REQUIRE(j % 2 ? EqualRect(&expanded, &outer)
                    : outer.right > expanded.right);
      auto hit = [&](LONG px, LONG py) {
        return SendMessageW(window, WM_NCHITTEST, 0, MAKELPARAM(px, py));
      };
      REQUIRE(hit(outer.left + 1, outer.top + 1) == HTTRANSPARENT);
      REQUIRE(hit(initial.left + 2, initial.top + 2) == HTCLIENT);
    }
    if (!i && server && !upward &&
        fs::exists(theme.parent_path() / L"motion.novafx")) {
      REQUIRE(GetModuleHandleW(L"NovaMotionRenderer.dll"));
      const UINT_PTR motion_timer = 20261230;
      for (int show = 0; show < 2; ++show) {
        const auto jobs = nova_theme::submissions.load();
        ui.Show();
        UpdateWindow(window);
        const auto deadline = GetTickCount64() + nova_theme::kTimeout;
        MSG message{};
        for (;;) {
          REQUIRE(GetTickCount64() < deadline);
          if (!PeekMessageW(&message, window, 0, 0, PM_REMOVE)) {
            Sleep(5);
            continue;
          }
          DispatchMessageW(&message);
          if (message.message == WM_TIMER && message.wParam == motion_timer)
            break;
        }
        UpdateWindow(window);
        const RECT same = Bounds(window);
        REQUIRE(EqualRect(&expanded, &same) && nova_theme::submissions == jobs);
        ui.Hide();
        REQUIRE(!IsWindowVisible(window) && !KillTimer(window, motion_timer));
      }
      puts("Motion timer stops while hidden and restarts on show.");
    }
    const auto populated = ctx;
    ctx.preedit.str.clear();
    ctx.cinfo.candies.clear();
    ui.Refresh();
    REQUIRE(!layered());
    const unsigned jobs = nova_theme::submissions;
    if (i == 0) {
      ctx = populated;
      ui.Refresh();
      REQUIRE(layered() && nova_theme::submissions == jobs);
      ui.status().composing = false;
      ui.Hide();
      ui.status().composing = true;
      ui.Refresh();
      REQUIRE(layered() && nova_theme::submissions == jobs);
    } else if (server && upward) {
      // Late timer messages can't purge a newly suspended scene. Under
      // memory pressure only the checkpoint should survive, even when idle.
      SendMessageW(window, WM_TIMER, 20261216, 0);
      REQUIRE(GetModuleHandleW(L"NovaSkinRenderer.dll"));
      SendMessageW(window, WM_COMPACTING, 0, 0);
      REQUIRE(!GetModuleHandleW(L"NovaSkinRenderer.dll"));
      ctx = populated;
      ui.Refresh();
      REQUIRE(!layered() && nova_theme::submissions == jobs + 1);
    } else {
      if (server) {
        SendMessageW(window, nova_theme::kThemeChanged, 0, 0);
        REQUIRE(!GetModuleHandleW(L"NovaSkinRenderer.dll"));
      }
      ctx = populated;
    }
    nova_theme::panel_skin.clear();
    ui.Refresh();
    const RECT plain = Bounds(window);
    REQUIRE(!layered() && EqualRect(&initial, &plain));
  }
  ui.Destroy(true);
}
}  // namespace

int wmain(int argc, wchar_t** argv) try {
  REQUIRE(argc == 3);
  PanelDpiScope dpi;
  REQUIRE(
      AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(), kPanelDpi));
  REQUIRE(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
  nova_theme::component = fs::absolute(argv[1]);
  const auto theme = fs::absolute(argv[2]) / L"theme.yaml";
  nova_theme::panel_theme.reset(nova_ui_theme_load(theme.u8string().c_str()),
                                nova_ui_theme_free);
  REQUIRE(nova_theme::panel_theme);
  for (bool server : {false, true})
    for (bool upward : {false, true})
      CheckPanel(server, upward, theme);
  REQUIRE(nova_theme::submissions == 9 && nova_theme::lookups == 8);
  CheckRetention();
  CheckPreload(theme);
  nova_theme::panel_theme.reset();
  CoUninitialize();
  puts("Hidden panel input mask tests passed.");
  return 0;
} catch (const std::exception& e) {
  fprintf(stderr, "Panel test failed: %s\n", e.what());
  return 1;
}
