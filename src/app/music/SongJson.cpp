#include "app/music/SongJson.h"

#include <string>
#include <vector>

namespace SongJson {

    nlohmann::json write(const MusicSearch::Song& song) {
        return {{"id", song.id},
                {"name", song.name},
                {"artists", song.artists},
                {"artistIds", song.artistIds},
                {"artistNames", song.artistNames},
                {"translation", song.translation},
                {"album", song.album},
                {"albumId", song.albumId},
                {"mvId", song.mvId},
                {"cover", song.cover},
                {"durationMs", song.durationMs},
                {"vip", song.vip},
                {"copyrightExempt", song.copyright == MusicSearch::Copyright::Exempt && !song.copyrightSession},
                {"file", song.file},
                {"sourceId", song.sourceId},
                {"sourceType", song.sourceType}};
    }

    MusicSearch::Song read(const nlohmann::json& data) {
        MusicSearch::Song song;
        if (!data.is_object()) {
            return song;
        }
        song.id = data.value("id", (std::int64_t) 0);
        song.name = data.value("name", std::string());
        song.artists = data.value("artists", std::string());
        if (data.contains("artistIds") && data["artistIds"].is_array()) {
            for (const nlohmann::json& id : data["artistIds"]) {
                song.artistIds.push_back(id.is_number_integer() ? id.get<std::int64_t>() : 0);
            }
        }
        if (data.contains("artistNames") && data["artistNames"].is_array()) {
            for (const nlohmann::json& name : data["artistNames"]) {
                song.artistNames.push_back(name.is_string() ? name.get<std::string>() : std::string());
            }
        }
        song.artistIds.resize(song.artistNames.size(), 0);
        song.translation = data.value("translation", std::string());
        song.album = data.value("album", std::string());
        song.albumId = data.value("albumId", (std::int64_t) 0);
        song.mvId = data.value("mvId", (std::int64_t) 0);
        song.cover = data.value("cover", std::string());
        song.durationMs = data.value("durationMs", (std::int64_t) 0);
        song.vip = data.value("vip", false);
        song.file = data.value("file", std::string());
        song.sourceId = data.value("sourceId", (std::int64_t) 0);
        song.sourceType = data.value("sourceType", std::string());
        if (data.value("copyrightExempt", false)) {
            song.copyright = MusicSearch::Copyright::Exempt;
        }
        return song;
    }
}
