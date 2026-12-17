#include "app/music/Profile.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"
#include "app/music/Users.h"
#include "app/system/Pixels.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <system_error>
#include <vector>

namespace Profile {

    namespace {
        constexpr int AVATAR_SIDE = 640;

        std::vector<Province> provinces;
        bool regionsBusy = false;
        bool regionsDone = false;
        std::vector<Binding> bound;
        bool bindingsBusy = false;
        bool bindingsDone = false;
        std::string bindingsError;
        bool savingNow = false;
        bool uploadingNow = false;
        int generation = 0;

        std::string problemOf(const b_music_base_ncm::Error& error) {
            if (error.code == b_music_base_ncm::Errc::ApiError) {
                for (unsigned char c : error.message) {
                    if (c >= 0x80) {
                        return error.message;
                    }
                }
            }
            return MusicApi::describe(error);
        }

        void loadRegions() {
            if (regionsBusy || regionsDone || !MusicApi::ready()) {
                return;
            }
            regionsBusy = true;
            int serial = generation;
            MusicApi::request<b_music_base_ncm::RegionTable>(
                    [](MusicApi::Client& client) { return client.get_region_codes(); },
                    [serial](MusicApi::Result<b_music_base_ncm::RegionTable> result) {
                        if (serial != generation) {
                            return;
                        }
                        regionsBusy = false;
                        if (!result) {
                            return;
                        }
                        regionsDone = true;
                        provinces.clear();
                        for (const b_music_base_ncm::RegionProvince& province : result->provinces) {
                            Province item;
                            item.id = province.id;
                            item.name = province.name;
                            for (const b_music_base_ncm::RegionCity& city : province.cities) {
                                item.cities.push_back({city.id, city.name});
                            }
                            provinces.push_back(std::move(item));
                        }
                    });
        }

        std::filesystem::path squareFile(const Pixels& image, int x, int y, int side, int& size, std::string& problem) {
            x = std::clamp(x, 0, std::max(0, image.width - 1));
            y = std::clamp(y, 0, std::max(0, image.height - 1));
            side = std::max(1, std::min({side, image.width - x, image.height - y}));
            int target = std::min(side, AVATAR_SIDE);
            size = target;
            Pixels square = Pixels::resized(image, x, y, side, side, target, target);
            std::string encoded = Pixels::encodePng(square);
            if (encoded.empty()) {
                problem = "图片处理失败";
                return {};
            }
            std::error_code error;
            std::filesystem::path folder = std::filesystem::temp_directory_path(error);
            if (error) {
                problem = "图片处理失败";
                return {};
            }
            std::random_device random;
            std::filesystem::path out = folder / ("b-music-avatar-" + std::to_string(random()) + ".png");
            std::ofstream file(out, std::ios::binary | std::ios::trunc);
            file.write(encoded.data(), (std::streamsize) encoded.size());
            if (!file) {
                problem = "图片处理失败";
                return {};
            }
            return out;
        }

        struct Upload {
            std::string url;
            std::string problem;
        };
    }

    const std::vector<Province>& regions() {
        loadRegions();
        return provinces;
    }

    bool regionsLoading() {
        return regionsBusy;
    }

    const std::vector<Binding>& bindings() {
        return bound;
    }

    bool bindingsLoaded() {
        return bindingsDone;
    }

    const std::string& bindingsProblem() {
        return bindingsError;
    }

    void reloadBindings() {
        if (bindingsBusy || !Account::signedIn() || !MusicApi::ready()) {
            return;
        }
        bindingsBusy = true;
        bindingsError.clear();
        int serial = generation;
        std::int64_t id = Account::profile().userId;
        MusicApi::request<std::vector<b_music_base_ncm::UserBinding>>(
                [id](MusicApi::Client& client) { return client.get_user_bindings(id); },
                [serial](MusicApi::Result<std::vector<b_music_base_ncm::UserBinding>> result) {
                    if (serial != generation) {
                        return;
                    }
                    bindingsBusy = false;
                    if (!result) {
                        bindingsError = problemOf(result.error());
                        return;
                    }
                    bindingsDone = true;
                    bound.clear();
                    for (const b_music_base_ncm::UserBinding& item : *result) {
                        bound.push_back({item.type, item.display, item.has_password});
                    }
                });
    }

    bool saving() {
        return savingNow;
    }

    bool uploading() {
        return uploadingNow;
    }

    void save(const b_music_base_ncm::UserProfileUpdate& update, Done done) {
        if (savingNow || !Account::signedIn() || !MusicApi::ready()) {
            return;
        }
        savingNow = true;
        int serial = generation;
        std::int64_t id = Account::profile().userId;
        MusicApi::request<bool>([update](MusicApi::Client& client) { return client.update_user_profile(update); },
                                [serial, id, update, done](MusicApi::Result<bool> result) {
                                    if (serial != generation) {
                                        return;
                                    }
                                    savingNow = false;
                                    if (!result || !*result) {
                                        done(result ? std::string("保存失败") : problemOf(result.error()));
                                        return;
                                    }
                                    Account::updateProfile(update.nickname, std::string());
                                    Users::open(id);
                                    done(std::string());
                                });
    }

    void uploadAvatar(std::shared_ptr<const Pixels> image, int x, int y, int side, Done done) {
        if (uploadingNow || !image || side <= 0 || !Account::signedIn() || !MusicApi::ready()) {
            return;
        }
        uploadingNow = true;
        int serial = generation;
        std::int64_t id = Account::profile().userId;
        MusicApi::request<Upload>(
                [image, x, y, side](MusicApi::Client& client) -> MusicApi::Result<Upload> {
                    Upload out;
                    int size = 0;
                    std::filesystem::path square = squareFile(*image, x, y, side, size, out.problem);
                    if (square.empty()) {
                        return out;
                    }
                    auto result = client.update_user_avatar(square, size, 0, 0);
                    std::error_code ignored;
                    std::filesystem::remove(square, ignored);
                    if (!result) {
                        out.problem = problemOf(result.error());
                    } else {
                        out.url = *result;
                    }
                    return out;
                },
                [serial, id, done](MusicApi::Result<Upload> result) {
                    if (serial != generation) {
                        return;
                    }
                    uploadingNow = false;
                    if (!result) {
                        done(problemOf(result.error()));
                        return;
                    }
                    if (!result->problem.empty() || result->url.empty()) {
                        done(result->problem.empty() ? std::string("头像上传失败") : result->problem);
                        return;
                    }
                    Account::updateProfile(std::string(), result->url);
                    Users::open(id);
                    done(std::string());
                });
    }

    void clear() {
        ++generation;
        bound.clear();
        bindingsBusy = false;
        bindingsDone = false;
        bindingsError.clear();
        savingNow = false;
        uploadingNow = false;
        regionsBusy = false;
    }
}
