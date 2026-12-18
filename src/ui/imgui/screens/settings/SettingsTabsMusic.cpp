#include "ui/imgui/screens/settings/SettingsScreenInternal.h"

#include "app/music/Downloads.h"
#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/screens/lyrics/LyricsAppearance.h"
#include "ui/imgui/screens/lyrics/LyricsView.h"
#include "ui/imgui/screens/shell/FileDialog.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/TextFieldWidget.h"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace SettingsScreen::detail {

    namespace {
        void audioRows(float y, bool blocked) {
            Page::label("播放音质", y);
            qualitySelect(false, y, blocked, DEVICE_W);
            y += Page::ROW_H;

            Page::label("输出设备", y);
            std::vector<std::pair<std::string, std::string>> outputs = {{std::string(), "系统默认"}};
            for (const std::string& name : Player::outputDevices()) {
                outputs.emplace_back(name, name);
            }
            std::string active = Player::outputDevice();
            select("settings#output",
                   ModeBinding::mapped<std::string>(
                           "settings#output", [] { return Player::outputDevice(); },
                           [](const std::string& name) { Player::setOutputDevice(name); }, std::move(outputs),
                           active.empty() ? "系统默认" : active),
                   y, blocked, DEVICE_W);
            y += Page::ROW_H;

            Page::label("音乐淡入淡出", y);
            toggle("settings#fade", [] { return Player::fade(); }, [](bool on) { Player::setFade(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("音量平衡", y);
            toggle(
                    "settings#balance", [] { return Player::volumeBalance(); },
                    [](bool on) { Player::setVolumeBalance(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("智能过渡", y);
            toggle(
                    "settings#automix", [] { return Player::automix(); }, [](bool on) { Player::setAutomix(on); }, y,
                    blocked);
        }

        void behaviorRows(float y, bool blocked) {
            Page::label("上一曲默认行为", y);
            select("settings#previousAction",
                   ModeBinding::mapped<Player::PreviousAction>(
                           "settings#previousAction", [] { return Player::previousAction(); },
                           [](Player::PreviousAction value) { Player::setPreviousAction(value); },
                           {{Player::PreviousAction::Restart, "回到这一曲开头"},
                            {Player::PreviousAction::Previous, "直接播放上一曲"}}),
                   y, blocked, DEVICE_W);
            y += Page::ROW_H;

            Page::label("漫游偏好", y);
            select("settings#roamTaste",
                   ModeBinding::mapped<Player::Taste>(
                           "settings#roamTaste", [] { return Player::taste(); },
                           [](Player::Taste value) { Player::setTaste(value); },
                           {{Player::Taste::Default, "默认"},
                            {Player::Taste::Familiar, "熟悉的歌"},
                            {Player::Taste::Explore, "没听过的歌"}}),
                   y, blocked, DEVICE_W);
        }

        void sourceRows(float y, bool blocked) {
            Page::label("无版权和试听歌曲使用其他音源", y);
            toggle(
                    "settings#unblock", [] { return Player::unblock(); }, [](bool on) { Player::setUnblock(on); }, y,
                    blocked);
            y += Page::ROW_H;

            Page::label("允许播放试听片段", y);
            toggle("settings#allowTrial", [] { return Player::allowTrial(); },
                   [](bool on) { Player::setAllowTrial(on); }, y, blocked);
        }

        void lyricContentRows(float y, bool blocked) {
            Page::label("歌词优先来源", y);
            select("settings#lyricPriority",
                   ModeBinding::mapped<Lyrics::Priority>(
                           "settings#lyricPriority", [] { return Lyrics::priority(); },
                           [](Lyrics::Priority value) { Lyrics::setPriority(value); },
                           {{Lyrics::Priority::Amll, "AMLL-TTML 数据库"},
                            {Lyrics::Priority::Ncm, "网易云歌词"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("歌词简繁转换", y);
            select("settings#lyricScript",
                   ModeBinding::mapped<Lyrics::Script>(
                           "settings#lyricScript", [] { return Lyrics::script(); },
                           [](Lyrics::Script value) { Lyrics::setScript(value); },
                           {{Lyrics::Script::Original, "不转换"},
                            {Lyrics::Script::Simplified, "简体"},
                            {Lyrics::Script::Traditional, "繁体"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("显示歌词翻译", y);
            toggle(
                    "settings#translation", [] { return configFlag("lyricTranslation", true); },
                    [](bool on) { setConfigFlag("lyricTranslation", on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("还原被打码的脏话", y);
            toggle(
                    "settings#fixFuck", [] { return configFlag("fixFuck", true); },
                    [](bool on) {
                        setConfigFlag("fixFuck", on);
                        Lyrics::reload();
                    },
                    y, blocked);
        }

        void lyricViewRows(float y, bool blocked) {
            Page::label("歌词显示模式", y);
            select("settings#lyricMode",
                   ModeBinding::mapped<bool>(
                           "settings#lyricMode", [] { return LyricsView::motion(); },
                           [](bool on) { LyricsView::setMotion(on); }, {{false, "滚动"}, {true, "动态"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("滚动歌词字体", y);
            fontRow("settings#scrollFont", UiFont::LYRIC_SCROLL, y, blocked);
            y += Page::ROW_H;

            Page::label("动态歌词字体", y);
            fontRow("settings#motionFont", UiFont::LYRIC_MOTION, y, blocked);
        }

        float effectRows(LyricsAppearance::Part part, float y, bool blocked) {
            for (const auto& effect : LyricsAppearance::effects) {
                if (effect.part != part) {
                    continue;
                }
                Page::label(effect.label, y);
                toggle(
                        std::string("settings#") + effect.key,
                        [effect] { return LyricsAppearance::options().*effect.value; },
                        [effect](bool on) { LyricsAppearance::setEffect(effect, on); }, y, blocked);
                y += Page::ROW_H;
            }
            return y;
        }

        void lyricScrollRows(float y, bool blocked) {
            effectRows(LyricsAppearance::Part::Lyrics, y, blocked);
        }

        void fullscreenRows(float y, bool blocked) {
            using namespace LyricsAppearance;
            Page::label("全屏播放器样式", y);
            select("settings#lyricPreset",
                   ModeBinding::mapped<Preset>("settings#lyricPreset", preset, apply,
                                               {{Preset::Classic, "经典样式"}, {Preset::Fluid, "流体样式"}}, "自定义"),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("全屏背景", y);
            select("settings#lyricBackground",
                   ModeBinding::mapped<Background>(
                           "settings#lyricBackground", [] { return options().background; }, setBackground,
                           {{Background::Classic, "封面模糊"}, {Background::Fluid, "流体配色"},
                            {Background::Solid, "纯色"}}),
                   y, blocked);
            y += Page::ROW_H;

            y = effectRows(LyricsAppearance::Part::Background, y, blocked);
            effectRows(LyricsAppearance::Part::Cover, y, blocked);
        }

        void desktopShowRows(float y, bool blocked) {
            Page::label("显示桌面歌词", y);
            toggle(
                    "settings#desktopLyrics", [] { return DesktopLyrics::enabled(); },
                    [](bool on) { DesktopLyrics::setEnabled(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("锁定桌面歌词", y);
            toggle(
                    "settings#desktopLocked", [] { return DesktopLyrics::locked(); },
                    [](bool on) { DesktopLyrics::setLocked(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("全屏时隐藏", y);
            toggle(
                    "settings#desktopYield", [] { return DesktopLyrics::hiddenOnFullscreen(); },
                    [](bool on) { DesktopLyrics::setHiddenOnFullscreen(on); }, y, blocked);
        }

        void desktopLayoutRows(float y, bool blocked) {
            Page::label("显示行数", y);
            select("settings#desktopLines",
                   ModeBinding::mapped<int>(
                           "settings#desktopLines", [] { return DesktopLyrics::lines(); },
                           [](int count) { DesktopLyrics::setLines(count); },
                           {{1, "1 句"}, {2, "2 句"}, {3, "3 句"}, {5, "5 句"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("对齐方式", y);
            select("settings#desktopAlign",
                   ModeBinding::mapped<int>(
                           "settings#desktopAlign", [] { return DesktopLyrics::align(); },
                           [](int value) { DesktopLyrics::setAlign(value); },
                           {{DesktopLyrics::ALIGN_LEFT, "左对齐"},
                            {DesktopLyrics::ALIGN_CENTER, "居中"},
                            {DesktopLyrics::ALIGN_RIGHT, "右对齐"}}),
                   y, blocked);
        }

        std::string folderText() {
            std::u8string text = Downloads::folder().u8string();
            return std::string(text.begin(), text.end());
        }

        void folderRows(float y, bool blocked) {
            const std::string label = "下载位置";
            Page::label(label, y);
            auto folder = std::make_shared<TextBinding>(
                    "settings#folder", [] { return folderText(); },
                    [](const std::string& text) {
                        Config::data()["downloadFolder"] = text;
                        Config::save();
                    },
                    "音乐文件夹里的 B Music");
            folder->limit = 260;
            const std::string choose = "选择";
            float chooseW = Page::buttonWidth(choose, Icon::FOLDER_OPEN);
            float chooseX = Page::controlRight() - chooseW;
            if (Page::button("settings#chooseFolder", choose, chooseX, y + Page::FIELD_Y, chooseW, false, blocked,
                             Icon::FOLDER_OPEN, Page::FIELD_H)) {
                FileDialog::openFolder("选择下载位置", [](const std::vector<std::filesystem::path>& folders) {
                    std::u8string text = folders.front().u8string();
                    Config::data()["downloadFolder"] = std::string(text.begin(), text.end());
                    Config::save();
                });
            }
            TextFieldWidget field(folder);
            float fieldRight = chooseX - 8.0f;
            float fieldW = std::clamp(fieldRight - afterLabel(label), 0.0f, WIDE_FIELD);
            float fieldX = fieldRight - fieldW;
            field.box(fieldX, y + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .radius(7.0f)
                    .bounds(fieldX, y + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .block(blocked);
            field.paint();
            y += Page::ROW_H;

            Page::label("打开下载文件夹", y);
            if (action("settings#openFolder", "打开", Icon::FOLDER_OPEN, y, blocked)) {
                Downloads::openFolder();
            }
            y += Page::ROW_H;

            Page::label("恢复默认位置", y);
            if (action("settings#resetFolder", "恢复", Icon::REFRESH, y, blocked)) {
                Config::data()["downloadFolder"] = std::string();
                Config::save();
            }
        }

        void fileRows(float y, bool blocked) {
            const std::string namingLabel = "音乐命名格式";
            float width = std::clamp(Page::controlRight() - afterLabel(namingLabel), 0.0f, SELECT_W);
            Page::label("下载音质", y);
            qualitySelect(true, y, blocked, width);
            y += Page::ROW_H;

            Page::label(namingLabel, y);
            select("settings#downloadNaming",
                   ModeBinding::mapped<Downloads::Naming>(
                           "settings#downloadNaming", [] { return Downloads::naming(); },
                           [](Downloads::Naming value) { Downloads::setNaming(value); },
                           {{Downloads::Naming::Title, "歌曲名"},
                            {Downloads::Naming::ArtistTitle, "歌手 - 歌曲名"},
                            {Downloads::Naming::TitleArtist, "歌曲名 - 歌手"}}),
                   y, blocked, width);
            y += Page::ROW_H;

            Page::label("文件分类", y);
            select("settings#downloadGrouping",
                   ModeBinding::mapped<Downloads::Grouping>(
                           "settings#downloadGrouping", [] { return Downloads::grouping(); },
                           [](Downloads::Grouping value) { Downloads::setGrouping(value); },
                           {{Downloads::Grouping::None, "关闭"},
                            {Downloads::Grouping::Artist, "按歌手分"},
                            {Downloads::Grouping::ArtistAlbum, "按歌手和专辑分"}}),
                   y, blocked, width);
        }
    }

    void drawPlayback(bool covered) {
        groupPage("settings#playback", covered,
                  {{"playback.audio", "音频", 5, audioRows},
                   {"playback.behavior", "播放行为", 2, behaviorRows},
                   {"playback.source", "音源", 2, sourceRows}});
    }

    void drawLyrics(bool covered) {
        int fullscreenCount = 2 + LyricsAppearance::effectCount(LyricsAppearance::Part::Background) +
                LyricsAppearance::effectCount(LyricsAppearance::Part::Cover);
        groupPage("settings#lyrics", covered,
                  {{"lyrics.content", "歌词内容", 4, lyricContentRows},
                   {"lyrics.view", "显示与字体", 3, lyricViewRows},
                   {"lyrics.scroll", "滚动歌词效果", LyricsAppearance::effectCount(LyricsAppearance::Part::Lyrics),
                    lyricScrollRows},
                   {"lyrics.fullscreen", "全屏播放器", fullscreenCount, fullscreenRows}});
    }

    void drawDesktopLyrics(bool covered) {
        groupPage("settings#desktop", covered,
                  {{"desktop.show", "显示", 3, desktopShowRows},
                   {"desktop.layout", "排版", 2, desktopLayoutRows}});
    }

    void drawDownloads(bool covered) {
        groupPage("settings#downloads", covered,
                  {{"downloads.files", "文件", 3, fileRows},
                   {"downloads.location", "位置", 3, folderRows}});
    }
}
