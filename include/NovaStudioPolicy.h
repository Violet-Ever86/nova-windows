#pragma once
#include <NovaPlugins.h>

namespace nova_studio {
using Plugin = nova_plugins::Plugin;
using Enabled = bool (*)(const Plugin&);
enum class Action { Ready, Install, Update, Enable };

inline bool compatible(const std::string& have, const std::string& need) {
  auto a = nova_plugins::version_tuple(have),
       b = nova_plugins::version_tuple(need);
  a.resize((std::max)(a.size(), b.size()));
  b.resize(a.size());
  return a >= b;
}

inline Action requirement(const std::vector<Plugin>& all,
                          const std::string& minimum,
                          Enabled enabled) {
  for (const auto& p : all) {
    if (p.id != "nova-skin-studio" || p.type != "studio" || !p.usable())
      continue;
    if (!compatible(p.version, minimum))
      return Action::Update;
    return enabled(p) ? Action::Ready : Action::Enable;
  }
  return Action::Install;
}

inline std::string dependency_error(const std::vector<Plugin>& all,
                                    const std::string& minimum,
                                    Enabled enabled) {
  switch (requirement(all, minimum, enabled)) {
    case Action::Install:
      return u8"请先安装星语皮肤工坊 ≥ " + minimum;
    case Action::Update:
      return u8"请先更新星语皮肤工坊至 ≥ " + minimum;
    case Action::Enable:
      return u8"请先在「已安装」启用星语皮肤工坊。";
    default:
      return {};
  }
}

inline std::string blocker(const Plugin& p,
                           const std::vector<Plugin>& all,
                           bool enable,
                           bool remove,
                           Enabled enabled) {
  if (enable && p.type == "importer")
    return dependency_error(all, p.min_studio, enabled);
  if (!enable && p.type == "studio")
    for (const auto& other : all)
      if (other.type == "importer" &&
          (remove || (other.usable() && enabled(other))))
        return std::string(remove ? u8"请先卸载「" : u8"请先停用「") +
               other.name + u8"」。";
  return {};
}

inline std::string check_install(const nova_plugins::Manifest& m,
                                 const std::vector<Plugin>& all,
                                 Enabled enabled) {
  const auto type = m.str("type");
  if (type == "importer") {
    auto reason = dependency_error(all, m.str("min_studio"), enabled);
    if (!reason.empty())
      return reason;
  }
  for (const auto& p : all) {
    if (p.id == m.str("id") && p.type != type &&
        (type == "studio" || type == "importer" || p.type == "studio" ||
         p.type == "importer"))
      return u8"不能用不同类型覆盖同名皮肤工具。";
    if (type == "studio" && p.type == "importer" && p.usable() &&
        !compatible(m.str("version"), p.min_studio))
      return u8"该版本不满足「" + p.name + u8"」的依赖。";
  }
  return {};
}
}  // namespace nova_studio
