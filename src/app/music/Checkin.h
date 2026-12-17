#pragma once

#include <string>
#include <vector>

namespace Checkin {

    struct Milestone {
        int day = 0;
        bool claimed = false;
    };

    struct Day {
        std::string label;
        bool done = false;
        bool today = false;
    };

    struct Status {
        bool fetched = false;
        bool loaded = false;
        bool signedToday = false;
        int streak = 0;
        std::vector<Milestone> milestones;
        bool musicLoaded = false;
        bool musicSignedToday = false;
        std::string musicText;
        std::vector<Day> musicDays;
        bool levelLoaded = false;
        int level = 0;
        float progress = 0.0f;
        int nowPlay = 0;
        int nextPlay = 0;
        int nowLogin = 0;
        int nextLogin = 0;
        bool levelFull = false;
    };

    const Status& status();
    bool signing();
    bool musicSigning();
    void refresh(bool force);
    void sign();
    void musicSign();
    bool autoEnabled();
    void setAuto(bool on);
    void poll();
    void clear();
}
