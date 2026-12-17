#pragma once

#include "app/system/Pixels.h"

#include <core/base/types.hpp>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Profile {

    struct City {
        int id = 0;
        std::string name;
    };

    struct Province {
        int id = 0;
        std::string name;
        std::vector<City> cities;
    };

    struct Binding {
        int type = 0;
        std::string display;
        bool hasPassword = false;
    };

    using Done = std::function<void(const std::string& problem)>;

    const std::vector<Province>& regions();
    bool regionsLoading();
    const std::vector<Binding>& bindings();
    bool bindingsLoaded();
    const std::string& bindingsProblem();
    void reloadBindings();
    bool saving();
    bool uploading();
    void save(const b_music_base_ncm::UserProfileUpdate& update, Done done);
    void uploadAvatar(std::shared_ptr<const Pixels> image, int x, int y, int side, Done done);
    void clear();
}
