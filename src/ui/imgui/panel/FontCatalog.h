#pragma once

#include <string>
#include <vector>

namespace FontCatalog {

    struct Style {
        std::string name;
        std::string file;
        int face = 0;
        int weight = 0;
        int heft = 400;
        bool italic = false;
    };

    struct Family {
        std::string name;
        std::string alias;
        std::vector<Style> styles;
    };

    void load();
    bool ready();
    const std::vector<Family>& families();
    const Style* pick(const Family& family, int heft);
}
