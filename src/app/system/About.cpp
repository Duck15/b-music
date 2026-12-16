#include "app/system/About.h"

#include "GitCommit.h"
#include "app/system/AppInfo.h"

namespace About {

    std::string versionLabel() {
        std::string label = std::string("v") + AppInfo::VERSION;
        if (*B_MUSIC_COMMIT != '\0') {
            label += std::string(" (") + B_MUSIC_COMMIT + ")";
        }
        return label;
    }
}
