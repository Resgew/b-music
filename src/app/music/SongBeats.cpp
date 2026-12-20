#include "app/music/SongBeats.h"
#include "app/music/MusicApi.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace SongBeats {

    namespace {
        constexpr size_t KEEP = 64;

        std::unordered_map<std::int64_t, std::vector<Beat>> grids;
        std::unordered_set<std::int64_t> waiting;

        std::vector<Beat> parse(const b_music_base_ncm::SongFeature& feature) {
            std::vector<Beat> out;
            if (!feature.beat || !feature.beat->downbeats) {
                return out;
            }
            double perBar = feature.beat->beats_per_bar;
            int bar = std::isfinite(perBar) && perBar >= 1.0 ? (int) perBar : 4;
            double first = feature.beat->beat_first;
            int index = std::isfinite(first) && first >= 1.0 ? std::min((int) first, bar) - 1 : 0;
            std::string_view rest = *feature.beat->downbeats;
            while (!rest.empty()) {
                size_t comma = rest.find(',');
                std::string piece(rest.substr(0, comma));
                char* end = nullptr;
                double value = std::strtod(piece.c_str(), &end);
                if (end != piece.c_str() && std::isfinite(value) && value >= 0.0) {
                    out.push_back({value, index % bar == 0});
                    index++;
                }
                if (comma == std::string_view::npos) {
                    break;
                }
                rest.remove_prefix(comma + 1);
            }
            std::stable_sort(out.begin(), out.end(), [](const Beat& a, const Beat& b) { return a.ms < b.ms; });
            return out;
        }
    }

    const std::vector<Beat>* grid(std::int64_t song) {
        if (song <= 0) {
            return nullptr;
        }
        auto found = grids.find(song);
        if (found != grids.end()) {
            return found->second.empty() ? nullptr : &found->second;
        }
        if (!MusicApi::ready()) {
            return nullptr;
        }
        if (grids.size() >= KEEP) {
            grids.clear();
        }
        grids[song];
        waiting.insert(song);
        MusicApi::request<std::vector<b_music_base_ncm::SongFeature>>(
                [song](MusicApi::Client& client) {
                    std::int64_t ids[] = {song};
                    return client.get_song_features(ids);
                },
                [song](MusicApi::Result<std::vector<b_music_base_ncm::SongFeature>> result) {
                    waiting.erase(song);
                    auto found = grids.find(song);
                    if (found == grids.end() || !result) {
                        return;
                    }
                    for (const b_music_base_ncm::SongFeature& feature : *result) {
                        if (feature.song_id == song) {
                            found->second = parse(feature);
                        }
                    }
                });
        return nullptr;
    }

    bool pending(std::int64_t song) {
        return waiting.contains(song);
    }
}
