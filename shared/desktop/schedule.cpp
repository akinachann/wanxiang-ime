// SPDX-License-Identifier: GPL-3.0-only
#include "desktop.h"
#include "files.h"
#include "WanxiangWebDavSchedule.h"

extern "C" int64_t WXNextSync(const char *user, int64_t after) {
    using namespace weasel::webdav;
    using namespace wanxiang;
    try {
        const auto base = fs::path(user) / ".webdav";
        if (!fs::is_directory(fs::symlink_status(base)) || !regular(base / "settings.json"))
            return 0;
        const auto settings = YAML::Load(read(base / "settings.json", 16384));
        if (!settings["enabled"].as<bool>())
            return 0;
        Schedule schedule{static_cast<ScheduleMode>(settings["mode"].as<unsigned>()),
                          settings["minutes"].as<unsigned>()};
        return NextScheduledSync(schedule, after);
    } catch (...) {
        return 0;
    }
}
