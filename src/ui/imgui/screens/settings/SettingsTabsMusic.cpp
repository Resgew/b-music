#include "ui/imgui/screens/settings/SettingsScreenInternal.h"

#include "app/music/Anthology.h"
#include "app/music/Downloads.h"
#include "app/music/LocalMusic.h"
#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Text.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/screens/lyrics/LyricsAppearance.h"
#include "ui/imgui/screens/lyrics/LyricsView.h"
#include "ui/imgui/screens/shell/FileDialog.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/SwatchWidget.h"
#include "ui/imgui/widget/TextFieldWidget.h"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace SettingsScreen::detail {

    namespace {
        using spec::Group;
        using spec::Row;
        using spec::RowKind;

        constexpr const char* SOURCES_ID = "settings#unblockSources";

        struct SourceChoice final : Choice {
            SourceChoice() : Choice(SOURCES_ID) {}

            std::vector<std::string> options() override {
                std::vector<std::string> out;
                for (const auto& source : Player::sourceOptions().sources) {
                    out.emplace_back(source.id);
                }
                return out;
            }

            bool multi() override {
                return true;
            }

            std::string optionLabel(const std::string& option) override {
                const auto* source = Player::sourceOptions().find(option);
                return source ? source->name : option;
            }

            bool selected(const std::string& option) override {
                const auto* source = Player::sourceOptions().find(option);
                return source && source->enabled;
            }

            void choose(const std::string& option) override {
                const auto* source = Player::sourceOptions().find(option);
                if (source && Player::unblock()) {
                    Player::setSourceEnabled(source->provider, !source->enabled);
                }
            }

            std::string label() override {
                std::string text;
                for (const auto& source : Player::sourceOptions().sources) {
                    if (source.enabled) {
                        if (!text.empty()) {
                            text += "、";
                        }
                        text += source.name;
                    }
                }
                return text.empty() ? "全部停用" : text;
            }

            bool reorderable() override {
                return true;
            }

            void reorder(int from, int to) override {
                if (Player::unblock() && from >= 0 && to >= 0) {
                    Player::moveSource((size_t) from, (size_t) to);
                }
            }
        };

        void desktopLyricsColorRow(float y, bool blocked) {
            static const auto played = Bind::color("settings#desktopPlayedColor", DesktopLyrics::playedColor,
                                                   DesktopLyrics::setPlayedColor);
            static const auto unplayed = Bind::color("settings#desktopUnplayedColor", DesktopLyrics::unplayedColor,
                                                     DesktopLyrics::setUnplayedColor);
            float right = Page::controlRight();
            auto swatch = [&](const std::string& label, const std::shared_ptr<ColorBinding>& color, uint32_t fallback) {
                color->resetTo(fallback);
                color->opaque = true;
                float x = right - 15.0f;
                float left = x - 8.0f - UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textLine(label, left, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                SwatchWidget widget(color);
                widget.swatchAt(x, y + Page::SWATCH_Y)
                        .picker(x - 214.0f - 12.0f, y - 120.0f)
                        .hoverRing()
                        .block(blocked);
                widget.paint();
                UiRender::outline(x, y + Page::SWATCH_Y, 15.0f, 15.0f, 5.0f, UiTheme::border(UiTheme::outlineSoft()));
                right = left - 18.0f;
            };
            swatch("未播", unplayed, DesktopLyrics::defaultUnplayedColor());
            swatch("已播", played, DesktopLyrics::defaultPlayedColor());
            Page::label("桌面歌词颜色", y, std::max(0.0f, right - Page::labelX()), blocked);
        }

        const char* effectKeywords(const char* key) {
            std::string_view sv(key);
            if (sv == "lyricBackgroundMotion") {
                return "背景 流动 动画 全屏 background motion";
            }
            if (sv == "lyricBackgroundPulse") {
                return "背景 节拍 跳动 律动 pulse beat";
            }
            if (sv == "lyricBackgroundVoice") {
                return "背景 流体 沙面 沙纹 歌声 人声 音高 起伏 voice pitch";
            }
            if (sv == "lyricBackgroundGlint") {
                return "背景 流体 沙粒 高音 闪光 treble glint";
            }
            if (sv == "lyricBackgroundSwell") {
                return "背景 流体 音量 响度 亮度 流速 volume loudness";
            }
            if (sv == "lyricWordHighlight") {
                return "逐字 逐字歌词 卡拉OK 高亮 word highlight";
            }
            if (sv == "lyricSpring") {
                return "弹簧 滚动 动画 spring scroll";
            }
            if (sv == "lyricFocusBlur") {
                return "聚焦 模糊 高亮 focus blur";
            }
            if (sv == "lyricFoldBacking") {
                return "副歌词 和声 背景人声 折叠 展开 backing vocal fold";
            }
            if (sv == "lyricCoverSpring") {
                return "封面 缩放 动画 cover spring";
            }
            if (sv == "lyricNoLyricsAnthology") {
                return "文选 纯音乐 无歌词 封面 左侧 居左 诗词 文章 选段 anthology instrumental missing cover left "
                       "reading poem";
            }
            return "";
        }

        void appendEffectRows(std::vector<Row>& rows, LyricsAppearance::Part part) {
            for (const auto& effect : LyricsAppearance::effects) {
                if (effect.part != part) {
                    continue;
                }
                rows.push_back(Row::toggle(
                        std::string("settings#") + effect.key, effect.label,
                        [effect] { return LyricsAppearance::options().*effect.value; },
                        [effect](bool on) { LyricsAppearance::setEffect(effect, on); }, effectKeywords(effect.key),
                        [effect] {
                            return !effect.fluidOnly ||
                                    LyricsAppearance::options().background == LyricsAppearance::Background::Fluid;
                        }));
            }
        }

        std::string folderText() {
            std::u8string text = Downloads::folder().u8string();
            return std::string(text.begin(), text.end());
        }

        void folderRow(float y, bool blocked) {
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
        }

        void officialDownloadDirRow(float y, bool blocked) {
            const std::string label = "网易云下载目录";
            Page::label(label, y);
            auto officialDir = std::make_shared<TextBinding>(
                    "settings#localOfficialDir", [] { return LocalMusic::officialDownloadDir(); },
                    [](const std::string& text) { LocalMusic::setOfficialDownloadDir(text); }, "留空时自动查找");
            officialDir->limit = 260;
            const std::string choose = "选择";
            float chooseW = Page::buttonWidth(choose, Icon::FOLDER_OPEN);
            float chooseX = Page::controlRight() - chooseW;
            if (Page::button("settings#chooseLocalOfficialDir", choose, chooseX, y + Page::FIELD_Y, chooseW, false,
                             blocked, Icon::FOLDER_OPEN, Page::FIELD_H)) {
                FileDialog::openFolder("选择网易云下载目录", [](const std::vector<std::filesystem::path>& folders) {
                    if (!folders.empty()) {
                        std::u8string text = folders.front().u8string();
                        LocalMusic::setOfficialDownloadDir(std::string(text.begin(), text.end()));
                    }
                });
            }
            TextFieldWidget field(officialDir);
            float fieldRight = chooseX - 8.0f;
            float fieldW = std::clamp(fieldRight - afterLabel(label), 0.0f, WIDE_FIELD);
            float fieldX = fieldRight - fieldW;
            field.box(fieldX, y + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .radius(7.0f)
                    .bounds(fieldX, y + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .block(blocked);
            field.paint();
        }

        void detectedOfficialDirRow(float y, bool blocked) {
            const std::string label = "自动找到的目录";
            Page::label(label, y);
            std::string detected = LocalMusic::detectedOfficialDownloadDir();
            float room = std::max(40.0f, Page::controlRight() - afterLabel(label));
            std::string shown = UiFont::fitEnd(detected, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room);
            float textW = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float textX = Page::controlRight() - textW;
            UiRender::textLine(shown, textX, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                               UiWidgets::TEXT_SMALL);
            if (!blocked && shown != detected && NewUi::hit(textX, y, textW, Page::ROW_H)) {
                Page::tooltip(detected, textX, y, textW, Page::ROW_H);
            }
        }

        void anthologyPathRow(float y, bool blocked) {
            const std::string label = "本地文选路径";
            Page::label(label, y);
            auto path = std::make_shared<TextBinding>(
                    "settings#anthologyPath", [] { return Anthology::customPath(); },
                    [](const std::string& text) { Anthology::setCustomPath(text); },
                    "支持 .txt / .md / .json 文件或目录");
            path->limit = 260;
            const std::string pickFolder = "目录";
            const std::string pickFile = "文件";
            float folderW = Page::buttonWidth(pickFolder, Icon::FOLDER_OPEN);
            float fileW = Page::buttonWidth(pickFile, Icon::BOOKMARK);
            float folderX = Page::controlRight() - folderW;
            float fileX = folderX - 6.0f - fileW;
            if (Page::button("settings#chooseAnthologyFolder", pickFolder, folderX, y + Page::FIELD_Y, folderW, false,
                             blocked, Icon::FOLDER_OPEN, Page::FIELD_H)) {
                FileDialog::openFolder("选择本地文选目录", [](const std::vector<std::filesystem::path>& folders) {
                    if (!folders.empty()) {
                        Anthology::setCustomPath(Text::fromPath(folders.front()));
                    }
                });
            }
            if (Page::button("settings#chooseAnthologyFile", pickFile, fileX, y + Page::FIELD_Y, fileW, false, blocked,
                             Icon::BOOKMARK, Page::FIELD_H)) {
                FileDialog::openFiles("选择本地文选文件", {{"文选文件", {"txt", "md", "json"}}}, false,
                                      [](const std::vector<std::filesystem::path>& files) {
                                          if (!files.empty()) {
                                              Anthology::setCustomPath(Text::fromPath(files.front()));
                                          }
                                      });
            }
            TextFieldWidget field(path);
            float fieldRight = fileX - 8.0f;
            float fieldW = std::clamp(fieldRight - afterLabel(label), 0.0f, WIDE_FIELD);
            float fieldX = fieldRight - fieldW;
            field.box(fieldX, y + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .radius(7.0f)
                    .bounds(fieldX, y + Page::FIELD_Y, fieldW, Page::FIELD_H)
                    .block(blocked);
            field.paint();
        }
    }

    std::vector<Group> playbackGroups() {
        return {
                {"playback.audio", "音频",
                 [] {
                     return std::vector<Row>{
                             Row::customSelect(
                                     "settings#quality", "播放音质", "音质 码率 无损 音质和设备 quality bitrate",
                                     [](float y, bool blocked, float w) { qualitySelect(false, y, blocked, w); },
                                     DEVICE_W),
                             Row::select(
                                     "settings#output", "输出设备",
                                     [] {
                                         std::vector<std::pair<std::string, std::string>> outputs = {
                                                 {std::string(), "系统默认"}};
                                         for (const std::string& name : Player::outputDevices()) {
                                             outputs.emplace_back(name, name);
                                         }
                                         std::string active = Player::outputDevice();
                                         return ModeBinding::mapped<std::string>(
                                                 "settings#output", [] { return Player::outputDevice(); },
                                                 [](const std::string& name) { Player::setOutputDevice(name); },
                                                 std::move(outputs), active.empty() ? "系统默认" : active);
                                     },
                                     "音频 输出 声卡 扬声器 耳机 音质和设备 output device", DEVICE_W),
                             Row::toggle(
                                     "settings#fade", "音乐淡入淡出", [] { return Player::fade(); },
                                     [](bool on) { Player::setFade(on); },
                                     "淡入 淡出 渐变 效果 播放音效 fade crossfade"),
                             Row::toggle(
                                     "settings#balance", "音量平衡", [] { return Player::volumeBalance(); },
                                     [](bool on) { Player::setVolumeBalance(on); },
                                     "响度 音量 均衡 效果 播放音效 balance normalize"),
                             Row::toggle(
                                     "settings#automix", "智能过渡", [] { return Player::automix(); },
                                     [](bool on) { Player::setAutomix(on); },
                                     "过渡 自动混音 效果 播放音效 automix transition"),
                     };
                 }},
                {"playback.behavior", "播放行为",
                 [] {
                     return std::vector<Row>{
                             Row::select(
                                     "settings#previousAction", "上一曲默认行为",
                                     [] {
                                         return ModeBinding::mapped<Player::PreviousAction>(
                                                 "settings#previousAction", [] { return Player::previousAction(); },
                                                 [](Player::PreviousAction value) { Player::setPreviousAction(value); },
                                                 {{Player::PreviousAction::Restart, "回到这一曲开头"},
                                                  {Player::PreviousAction::Previous, "直接播放上一曲"}});
                                     },
                                     "上一首 播放控制 开头 重播 previous restart", DEVICE_W),
                             Row::select(
                                     "settings#roamTaste", "漫游偏好",
                                     [] {
                                         return ModeBinding::mapped<Player::Taste>(
                                                 "settings#roamTaste", [] { return Player::taste(); },
                                                 [](Player::Taste value) { Player::setTaste(value); },
                                                 {{Player::Taste::Default, "默认"},
                                                  {Player::Taste::Familiar, "熟悉的歌"},
                                                  {Player::Taste::Explore, "没听过的歌"}});
                                     },
                                     "漫游 推荐 口味 熟悉 探索 roam taste", DEVICE_W),
                     };
                 }},
                {"playback.source", "音源",
                 [] {
                     return std::vector<Row>{
                             Row::customSelect(
                                     SOURCES_ID, "自定义其他音源", "音源 优先级 排序 酷我 Kuwo GDStudio Toubiec source",
                                     [](float y, bool blocked, float w) {
                                         select(SOURCES_ID, std::make_shared<SourceChoice>(), y, blocked, w);
                                     },
                                     210.0f, Player::unblock),
                             Row::toggle(
                                     "settings#unblock", "无版权和试听歌曲使用其他音源",
                                     [] { return Player::unblock(); }, [](bool on) { Player::setUnblock(on); },
                                     "解封 音源 无版权 灰歌 替换 unblock source"),
                             Row::toggle(
                                     "settings#allowTrial", "允许播放试听片段", [] { return Player::allowTrial(); },
                                     [](bool on) { Player::setAllowTrial(on); }, "试听 片段 VIP 音源 trial preview"),
                     };
                 }},
                {"playback.local", "本地播放",
                 [] {
                     return std::vector<Row>{
                             Row::select(
                                     "settings#localHijackMode", "优先播放本地文件",
                                     [] {
                                         return ModeBinding::mapped<Player::LocalHijackMode>(
                                                 "settings#localHijackMode", [] { return Player::localHijackMode(); },
                                                 [](Player::LocalHijackMode value) {
                                                     Player::setLocalHijackMode(value);
                                                 },
                                                 {{Player::LocalHijackMode::Always,
                                                   Player::localHijackModeName(Player::LocalHijackMode::Always)},
                                                  {Player::LocalHijackMode::QualityMatch,
                                                   Player::localHijackModeName(Player::LocalHijackMode::QualityMatch)},
                                                  {Player::LocalHijackMode::FallbackOnly,
                                                   Player::localHijackModeName(Player::LocalHijackMode::FallbackOnly)},
                                                  {Player::LocalHijackMode::Off,
                                                   Player::localHijackModeName(Player::LocalHijackMode::Off)}});
                                     },
                                     "本地 播放 优先 音质 替换 文件 local", DEVICE_W),
                             Row::toggle(
                                     "settings#localHijackReport", "播放本地文件时上报听歌记录",
                                     [] { return Player::localHijackReport(); },
                                     [](bool on) { Player::setLocalHijackReport(on); },
                                     "本地 文件 听歌 记录 上报 打卡 排行 report"),
                     };
                 }},
        };
    }

    std::vector<Group> lyricsGroups() {
        return {
                {"lyrics.content", "歌词内容",
                 [] {
                     return std::vector<Row>{
                             Row::select(
                                     "settings#lyricPriority", "歌词优先来源",
                                     [] {
                                         return ModeBinding::mapped<Lyrics::Priority>(
                                                 "settings#lyricPriority", [] { return Lyrics::priority(); },
                                                 [](Lyrics::Priority value) { Lyrics::setPriority(value); },
                                                 {{Lyrics::Priority::Amll, "AMLL-TTML 数据库"},
                                                  {Lyrics::Priority::Ncm, "网易云歌词"}});
                                     },
                                     "来源 AMLL TTML 网易云 优先级 priority source"),
                             Row::select(
                                     "settings#lyricScript", "歌词简繁转换",
                                     [] {
                                         return ModeBinding::mapped<Lyrics::Script>(
                                                 "settings#lyricScript", [] { return Lyrics::script(); },
                                                 [](Lyrics::Script value) { Lyrics::setScript(value); },
                                                 {{Lyrics::Script::Original, "不转换"},
                                                  {Lyrics::Script::Simplified, "简体"},
                                                  {Lyrics::Script::Traditional, "繁体"}});
                                     },
                                     "简体 繁体 转换 script simplified traditional"),
                             Row::select(
                                     "settings#lyricTranslationLang", "翻译语言",
                                     [] {
                                         std::vector<std::pair<std::string, std::string>> options = {
                                                 {"all", "全部"}, {"zh-Hans", "简体中文"}, {"zh-Hant", "繁体中文"},
                                                 {"en", "英语"},  {"ja", "日语"},          {"ko", "韩语"},
                                                 {"fr", "法语"},  {"de", "德语"},          {"es", "西班牙语"},
                                                 {"ru", "俄语"},
                                         };
                                         auto hasCode = [&](const std::string& code) {
                                             for (const auto& [k, _] : options) {
                                                 if (k == code) {
                                                     return true;
                                                 }
                                             }
                                             return false;
                                         };
                                         for (const std::string& lang : Lyrics::translationLanguages()) {
                                             if (!lang.empty() && !hasCode(lang)) {
                                                 options.emplace_back(lang, Lyrics::translationLanguageLabel(lang));
                                             }
                                         }
                                         std::string active = Lyrics::translationLanguage();
                                         if (!active.empty() && !hasCode(active)) {
                                             options.emplace_back(active, Lyrics::translationLanguageLabel(active));
                                         }
                                         return ModeBinding::mapped<std::string>(
                                                 "settings#lyricTranslationLang",
                                                 [] { return Lyrics::translationLanguage(); },
                                                 [](const std::string& value) {
                                                     Lyrics::setTranslationLanguage(value);
                                                 },
                                                 std::move(options), Lyrics::translationLanguageLabel(active));
                                     },
                                     "翻译 语言 多语种 全部 中文 英文 日语 韩语 translation language multilingual all"),
                             Row::toggle(
                                     "settings#lyricFallbackMismatchedDynamic", "逐字歌词异常时按行回退",
                                     [] { return Lyrics::fallbackMismatchedDynamic(); },
                                     [](bool on) { Lyrics::setFallbackMismatchedDynamic(on); },
                                     "逐字 异常 省略 偏差 回退 校正 纠错 网易云 yrc lrc fallback mismatch"),
                             Row::toggle(
                                     "settings#lyricPreferLine", "网易云优先使用逐行歌词",
                                     [] { return Lyrics::preferLineLyrics(); },
                                     [](bool on) { Lyrics::setPreferLineLyrics(on); },
                                     "逐行 逐字 整首 回退 网易云 普通歌词 yrc lrc line prefer"),
                             Row::toggle(
                                     "settings#translation", "显示歌词翻译",
                                     [] { return configFlag("lyricTranslation", true); },
                                     [](bool on) { setConfigFlag("lyricTranslation", on); }, "翻译 双语 translation"),
                             Row::toggle(
                                     "settings#romanization", "显示罗马音",
                                     [] { return configFlag("lyricRomanization", false); },
                                     [](bool on) { setConfigFlag("lyricRomanization", on); },
                                     "罗马音 音译 注音 拼音 romaji romanization"),
                             Row::toggle(
                                     "settings#ruby", "显示振假名", [] { return configFlag("lyricRuby", true); },
                                     [](bool on) { setConfigFlag("lyricRuby", on); },
                                     "振假名 注音 假名 读音 日语 ruby furigana"),
                             Row::toggle(
                                     "settings#swapTranslationRoman", "对调翻译与罗马音",
                                     [] { return configFlag("lyricSwapTranslationRoman", false); },
                                     [](bool on) { setConfigFlag("lyricSwapTranslationRoman", on); },
                                     "对调 交换 顺序 翻译 罗马音 swap order translation romanization"),
                             Row::toggle(
                                     "settings#fixFuck", "还原被打码的脏话", [] { return configFlag("fixFuck", true); },
                                     [](bool on) {
                                         setConfigFlag("fixFuck", on);
                                         Lyrics::reload();
                                     },
                                     "脏话 打码 敏感词 星号 fix fuck"),
                     };
                 }},
                {"lyrics.view", "显示与字体",
                 [] {
                     return std::vector<Row>{
                             Row::select(
                                     "settings#lyricMode", "歌词显示模式",
                                     [] {
                                         return ModeBinding::mapped<bool>(
                                                 "settings#lyricMode", [] { return LyricsView::motion(); },
                                                 [](bool on) { LyricsView::setMotion(on); },
                                                 {{false, "滚动"}, {true, "动态"}});
                                     },
                                     "滚动 动态 显示模式 mode scroll motion"),
                             Row::font("settings#scrollFont", "滚动歌词字体", UiFont::LYRIC_SCROLL,
                                       "字体 滚动 font scroll"),
                             Row::font("settings#motionFont", "动态歌词字体", UiFont::LYRIC_MOTION,
                                       "字体 动态 font motion"),
                             Row::font("settings#desktopFont", "桌面歌词字体", UiFont::LYRIC_DESKTOP,
                                       "字体 桌面歌词 font desktop", [] { return DesktopLyrics::supported(); }),
                             Row::custom("settings#desktopColor", "桌面歌词颜色",
                                         "桌面歌词 颜色 配色 已播 未播 高亮 color swatch desktop",
                                         desktopLyricsColorRow, RowKind::Color,
                                         [] { return DesktopLyrics::supported(); }),
                     };
                 }},
                {"lyrics.scroll", "滚动歌词效果",
                 [] {
                     std::vector<Row> rows;
                     appendEffectRows(rows, LyricsAppearance::Part::Lyrics);
                     return rows;
                 }},
                {"lyrics.fullscreen", "全屏播放器",
                 [] {
                     using namespace LyricsAppearance;
                     std::vector<Row> rows = {
                             Row::select(
                                     "settings#lyricBackground", "全屏背景",
                                     [] {
                                         return ModeBinding::mapped<Background>("settings#lyricBackground",
                                                                                [] { return options().background; },
                                                                                setBackground,
                                                                                {{Background::Classic, "封面模糊"},
                                                                                 {Background::Fluid, "流体配色"},
                                                                                 {Background::Solid, "纯色"}});
                                     },
                                     "全屏 背景 封面模糊 流体配色 纯色 background"),
                     };
                     appendEffectRows(rows, LyricsAppearance::Part::Background);
                     appendEffectRows(rows, LyricsAppearance::Part::Cover);
                     return rows;
                 }},
                {"lyrics.anthology",
                 "文选",
                 [] {
                     std::vector<Row> rows;
                     appendEffectRows(rows, LyricsAppearance::Part::Anthology);
                     rows.push_back(Row::select(
                             "settings#anthologySource", "文选来源",
                             [] {
                                 return ModeBinding::mapped<Anthology::Source>(
                                         "settings#anthologySource", [] { return Anthology::source(); },
                                         [](Anthology::Source value) { Anthology::setSource(value); },
                                         {{Anthology::Source::Builtin, "内置精选"},
                                          {Anthology::Source::Custom, "仅本地文选"},
                                          {Anthology::Source::Mixed, "内置与本地混合"}});
                             },
                             "文选 来源 内置 本地 自定义 诗词 anthology source builtin custom mixed", SELECT_W,
                             [] { return LyricsAppearance::options().noLyricsAnthology; }));
                     rows.push_back(Row::custom(
                             "settings#anthologyPath", "本地文选路径",
                             "文选 路径 文件 目录 本地 诗词 散文 txt md json anthology path file folder",
                             [](float y, bool blocked) { anthologyPathRow(y, blocked); }, RowKind::Text,
                             [] {
                                 return LyricsAppearance::options().noLyricsAnthology &&
                                         Anthology::source() != Anthology::Source::Builtin;
                             }));
                     rows.push_back(Row::select(
                             "settings#anthologyRefresh", "文选刷新方式",
                             [] {
                                 return ModeBinding::mapped<Anthology::RefreshMode>(
                                         "settings#anthologyRefresh", [] { return Anthology::refreshMode(); },
                                         [](Anthology::RefreshMode value) { Anthology::setRefreshMode(value); },
                                         {{Anthology::RefreshMode::OnSong, "切歌时刷新"},
                                          {Anthology::RefreshMode::EveryMinute, "每分钟自动刷新"}});
                             },
                             "文选 刷新 切换 每分钟 自动 切歌 anthology refresh minute song", SELECT_W,
                             [] { return LyricsAppearance::options().noLyricsAnthology; }));
                     return rows;
                 },
                 {},
                 {},
                 {},
                 true},
        };
    }

    std::vector<Group> desktopLyricsGroups() {
        return {
                {"desktop.show", "显示",
                 [] {
                     return std::vector<Row>{
                             Row::toggle(
                                     "settings#desktopLyrics", "显示桌面歌词", [] { return DesktopLyrics::enabled(); },
                                     [](bool on) { DesktopLyrics::setEnabled(on); }, "桌面歌词 开关 desktop lyrics"),
                             Row::toggle(
                                     "settings#desktopLocked", "锁定桌面歌词", [] { return DesktopLyrics::locked(); },
                                     [](bool on) { DesktopLyrics::setLocked(on); }, "锁定 穿透 桌面歌词 lock"),
                             Row::toggle(
                                     "settings#desktopYield", "全屏时隐藏",
                                     [] { return DesktopLyrics::hiddenOnFullscreen(); },
                                     [](bool on) { DesktopLyrics::setHiddenOnFullscreen(on); },
                                     "全屏 隐藏 桌面歌词 fullscreen hide"),
                     };
                 }},
                {"desktop.layout", "排版",
                 [] {
                     return std::vector<Row>{
                             Row::select(
                                     "settings#desktopLines", "显示行数",
                                     [] {
                                         return ModeBinding::mapped<int>(
                                                 "settings#desktopLines", [] { return DesktopLyrics::lines(); },
                                                 [](int count) { DesktopLyrics::setLines(count); },
                                                 {{1, "1 句"}, {2, "2 句"}, {3, "3 句"}, {5, "5 句"}});
                                     },
                                     "行数 桌面歌词 lines"),
                             Row::select(
                                     "settings#desktopAlign", "对齐方式",
                                     [] {
                                         return ModeBinding::mapped<int>(
                                                 "settings#desktopAlign", [] { return DesktopLyrics::align(); },
                                                 [](int value) { DesktopLyrics::setAlign(value); },
                                                 {{DesktopLyrics::ALIGN_LEFT, "左对齐"},
                                                  {DesktopLyrics::ALIGN_CENTER, "居中"},
                                                  {DesktopLyrics::ALIGN_RIGHT, "右对齐"}});
                                     },
                                     "对齐 左对齐 居中 右对齐 桌面歌词 align"),
                     };
                 }},
        };
    }

    std::vector<Group> downloadsGroups() {
        return {
                {"downloads.files", "文件",
                 [] {
                     return std::vector<Row>{
                             Row::customSelect(
                                     "settings#downloadQuality", "下载音质", "下载 音质 码率 download quality",
                                     [](float y, bool blocked, float w) { qualitySelect(true, y, blocked, w); }),
                             Row::select(
                                     "settings#downloadNaming", "音乐命名格式",
                                     [] {
                                         return ModeBinding::mapped<Downloads::Naming>(
                                                 "settings#downloadNaming", [] { return Downloads::naming(); },
                                                 [](Downloads::Naming value) { Downloads::setNaming(value); },
                                                 {{Downloads::Naming::Title, "歌曲名"},
                                                  {Downloads::Naming::ArtistTitle, "歌手 - 歌曲名"},
                                                  {Downloads::Naming::TitleArtist, "歌曲名 - 歌手"}});
                                     },
                                     "命名 文件名 歌手 歌曲名 naming"),
                             Row::select(
                                     "settings#downloadGrouping", "文件分类",
                                     [] {
                                         return ModeBinding::mapped<Downloads::Grouping>(
                                                 "settings#downloadGrouping", [] { return Downloads::grouping(); },
                                                 [](Downloads::Grouping value) { Downloads::setGrouping(value); },
                                                 {{Downloads::Grouping::None, "关闭"},
                                                  {Downloads::Grouping::Artist, "按歌手分"},
                                                  {Downloads::Grouping::ArtistAlbum, "按歌手和专辑分"}});
                                     },
                                     "分类 文件夹 歌手 专辑 grouping"),
                     };
                 }},
                {"downloads.location", "位置",
                 [] {
                     return std::vector<Row>{
                             Row::custom(
                                     "settings#folder", "下载位置", "下载 文件夹 路径 目录 folder path",
                                     [](float y, bool blocked) { folderRow(y, blocked); }, RowKind::Text),
                             Row::action(
                                     "settings#openFolder", "打开下载目录", "打开", Icon::FOLDER_OPEN,
                                     [] { Downloads::openFolder(); }, "打开 下载 文件夹 open folder"),
                             Row::action(
                                     "settings#resetFolder", "恢复默认位置", "恢复", Icon::REFRESH,
                                     [] {
                                         Config::data()["downloadFolder"] = std::string();
                                         Config::save();
                                     },
                                     "恢复 默认 下载 位置 reset folder"),
                     };
                 }},
                {"downloads.local", "本地音乐",
                 [] {
                     return std::vector<Row>{
                             Row::custom(
                                     "settings#localOfficialDir", "网易云下载目录",
                                     "本地 官方 下载 目录 文件夹 路径 official dir folder",
                                     [](float y, bool blocked) { officialDownloadDirRow(y, blocked); }, RowKind::Text),
                             Row::custom(
                                     "settings#localOfficialDirDetected", "自动找到的目录",
                                     "本地 官方 下载 目录 自动 识别 路径 official detected dir",
                                     [](float y, bool blocked) { detectedOfficialDirRow(y, blocked); }, RowKind::Custom,
                                     [] {
                                         return LocalMusic::officialDownloadDir().empty() &&
                                                 !LocalMusic::detectedOfficialDownloadDir().empty();
                                     }),
                             Row::toggle(
                                     "settings#localAutoSyncOfficial", "自动同步网易云下载",
                                     [] { return LocalMusic::autoSyncOfficial(); },
                                     [](bool on) { LocalMusic::setAutoSyncOfficial(on); },
                                     "本地 同步 下载 网易云 客户端 sync"),
                             Row::toggle(
                                     "settings#localScanOnStart", "启动时扫描全部本地文件夹",
                                     [] { return LocalMusic::scanOnStart(); },
                                     [](bool on) { LocalMusic::setScanOnStart(on); },
                                     "本地 启动 扫描 文件夹 全量 local scan startup"),
                     };
                 }},
        };
    }
}
