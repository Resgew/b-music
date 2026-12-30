#include <core/audio/effects.hpp>
#include <core/client/json_helpers.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <locale>
#include <optional>
#include <sstream>
#include <utility>

namespace b_music_base_ncm::audio {

using namespace b_music_base_ncm::detail;

namespace {

constexpr std::array<const char *, 16> kEmotions{
    "default",   "ecstatic", "passionate", "energetic", "joyful", "sweet",
    "confident", "romantic", "relaxed",    "healing",   "calm",   "nostalgic",
    "lonely",    "sad",      "bitter",     "depressed"};
constexpr std::array<const char *, 4> kFamilies{
    "pop-family", "folk-family", "rhythm-family", "instrumental-family"};
constexpr std::array<const char *, 9> kModules{
    "eq", "cmp", "limiter", "bt", "peq", "se", "rvb", "dly", "rotate"};
constexpr double kSlack = 1e-4;

using Label = std::pair<std::string_view, int>;
constexpr Label kStrongLabels[] = {
    {"狂欢", 1},  {"热血励志", 2}, {"活力", 3},  {"欢快", 4},  {"甜蜜", 5},
    {"自信", 6},  {"浪漫", 7},     {"放松", 8},  {"治愈", 9},  {"平静", 10},
    {"思念", 11}, {"孤独", 12},    {"悲伤", 13}, {"苦情", 14}, {"抑郁", 15}};
constexpr Label kWeakLabels[] = {
    {"动感", 3},  {"高燃", 2},  {"气势汹汹", 2}, {"侵略性的", 2}, {"紧张", 2},
    {"愤怒", 2},  {"大气", 2},  {"快乐", 4},     {"幸福", 4},     {"轻快", 4},
    {"清新", 4},  {"滑稽", 4},  {"阳光", 4},     {"赞美", 4},     {"抒情", 7},
    {"情歌", 7},  {"调情", 7},  {"爱情", 7},     {"风流", 7},     {"可爱", 5},
    {"友情", 5},  {"亲情", 5},  {"感恩", 5},     {"温柔", 5},     {"正气", 6},
    {"正直", 6},  {"洒脱", 6},  {"自由", 6},     {"庄严", 6},     {"自豪", 6},
    {"慵懒", 8},  {"平和", 10}, {"梦幻", 9},     {"感人", 9},     {"憧憬", 11},
    {"遗憾", 11}, {"黑暗", 15}, {"惊悚", 15},    {"烦躁", 14}};
constexpr std::pair<std::int64_t, int> kGenreFamilies[] = {
    {1001, 1}, {1003, 1},  {1006, 3},   {1007, 3},   {1008, 2}, {1011, 3},
    {1012, 1}, {1014, 2},  {1015, 2},   {1017, 2},   {1022, 3}, {1026, 1},
    {1037, 1}, {1041, 2},  {1043, 1},   {1049, 2},   {1071, 1}, {1077, 1},
    {1263, 1}, {10119, 1}, {152124, 2}, {1060683, 3}};

using Spread = std::array<std::pair<double, double>, 15>;
constexpr Spread kTempo{{{120, 28.17},
                         {105, 32.62},
                         {105, 31.13},
                         {105, 29.65},
                         {106, 31.13},
                         {94, 31.13},
                         {86, 26.69},
                         {89, 28.17},
                         {84, 25.2},
                         {84, 28.17},
                         {82, 25.2},
                         {80, 23.72},
                         {75, 17.79},
                         {76, 19.27},
                         {84, 25.2}}};
constexpr Spread kLoudness{{{-8.21, 1.9},
                            {-8.64, 2.55},
                            {-8.87, 2.34},
                            {-9.45, 2.7},
                            {-9.75, 3.05},
                            {-9.25, 2.05},
                            {-10.51, 2.65},
                            {-11.02, 3.4},
                            {-10.68, 2.94},
                            {-13.23, 4.31},
                            {-10.4, 2.49},
                            {-11.53, 3.2},
                            {-10.66, 2.36},
                            {-10.86, 2.56},
                            {-10.65, 2.65}}};
constexpr Spread kDynamicRange{{{4.5, 2.37},
                                {5.4, 3.26},
                                {5.1, 2.97},
                                {5.1, 2.82},
                                {5.2, 2.82},
                                {6.2, 3.56},
                                {7.4, 4},
                                {6.7, 3.56},
                                {8, 4.15},
                                {8, 4},
                                {8.1, 4.15},
                                {8.7, 4.3},
                                {9.1, 4.15},
                                {9.8, 4.15},
                                {8.2, 4.15}}};
constexpr Spread kHighMel{{{-55.72, 5.7},
                           {-56.96, 6.63},
                           {-57.72, 6.71},
                           {-58.01, 6.83},
                           {-58.02, 7.7},
                           {-59.73, 5.4},
                           {-62.44, 5.68},
                           {-64.13, 8.01},
                           {-63.22, 6.65},
                           {-68.88, 9.41},
                           {-62.02, 5.28},
                           {-64.83, 6.26},
                           {-62.88, 4.7},
                           {-62.59, 4.45},
                           {-63.85, 6.01}}};
constexpr Spread kLowMel{{{-24.69, 3.09},
                          {-24.02, 3.19},
                          {-25.11, 3.5},
                          {-24.87, 3.44},
                          {-24.98, 3.74},
                          {-25.71, 3.21},
                          {-26.07, 3.4},
                          {-26.6, 3.99},
                          {-25.44, 3.58},
                          {-27.12, 4.05},
                          {-25.69, 3.05},
                          {-26.47, 3.48},
                          {-25.97, 3},
                          {-26.08, 3},
                          {-26.44, 3.74}}};
constexpr Spread kChorusLoudness{{{-7.71, 2.01},
                                  {-8.08, 2.59},
                                  {-8.37, 2.43},
                                  {-8.9, 2.79},
                                  {-9.14, 3.07},
                                  {-8.69, 2.18},
                                  {-9.96, 2.84},
                                  {-10.37, 3.39},
                                  {-10.03, 3.11},
                                  {-12.4, 4.14},
                                  {-9.83, 2.77},
                                  {-11.03, 3.36},
                                  {-10.18, 2.75},
                                  {-10.51, 2.98},
                                  {-10.11, 2.94}}};
constexpr Spread kRhythm{{{0.63, 0.18},
                          {0.64, 0.22},
                          {0.63, 0.21},
                          {0.62, 0.21},
                          {0.64, 0.22},
                          {0.59, 0.21},
                          {0.52, 0.19},
                          {0.56, 0.21},
                          {0.52, 0.22},
                          {0.48, 0.22},
                          {0.48, 0.18},
                          {0.46, 0.18},
                          {0.45, 0.16},
                          {0.45, 0.16},
                          {0.5, 0.19}}};
constexpr Spread kDrumTime{{{0.72, 0.3},
                            {0.79, 0.24},
                            {0.65, 0.36},
                            {0.58, 0.43},
                            {0.55, 0.49},
                            {0.46, 0.4},
                            {0.32, 0.37},
                            {0.25, 0.37},
                            {0.36, 0.43},
                            {0.02, 0.05},
                            {0.31, 0.33},
                            {0.2, 0.3},
                            {0.28, 0.3},
                            {0.3, 0.27},
                            {0.28, 0.36}}};
constexpr Spread kVocalTime{{{0.83, 0.16},
                             {0.75, 0.21},
                             {0.8, 0.19},
                             {0.78, 0.18},
                             {0.77, 0.18},
                             {0.86, 0.12},
                             {0.78, 0.16},
                             {0.72, 0.28},
                             {0.72, 0.21},
                             {0.62, 0.4},
                             {0.79, 0.13},
                             {0.74, 0.16},
                             {0.78, 0.12},
                             {0.78, 0.1},
                             {0.77, 0.16}}};
constexpr Spread kHarmonic{{{0.32, 0.07},
                            {0.31, 0.07},
                            {0.31, 0.07},
                            {0.3, 0.07},
                            {0.31, 0.09},
                            {0.31, 0.07},
                            {0.26, 0.07},
                            {0.26, 0.07},
                            {0.26, 0.07},
                            {0.23, 0.07},
                            {0.27, 0.06},
                            {0.25, 0.07},
                            {0.26, 0.06},
                            {0.26, 0.06},
                            {0.26, 0.07}}};
constexpr Spread kDrumEnergy{{{0.34, 0.16},
                              {0.26, 0.16},
                              {0.3, 0.18},
                              {0.23, 0.16},
                              {0.21, 0.18},
                              {0.23, 0.18},
                              {0.14, 0.15},
                              {0.15, 0.21},
                              {0.12, 0.15},
                              {0, 0.05},
                              {0.14, 0.13},
                              {0.08, 0.12},
                              {0.11, 0.1},
                              {0.11, 0.09},
                              {0.16, 0.16}}};
constexpr Spread kVocalRange{{{16.76, 1.76},
                              {16.57, 1.9},
                              {16.83, 1.91},
                              {16.32, 1.78},
                              {16.21, 1.84},
                              {16.88, 1.79},
                              {16.64, 1.91},
                              {16.81, 1.94},
                              {16.3, 1.88},
                              {16.26, 1.96},
                              {16.32, 1.78},
                              {16.47, 1.96},
                              {16.23, 1.79},
                              {16.58, 1.82},
                              {16.78, 2.09}}};
constexpr Spread kVocalEnergy{{{0.23, 0.13},
                               {0.24, 0.19},
                               {0.23, 0.16},
                               {0.3, 0.18},
                               {0.32, 0.21},
                               {0.27, 0.18},
                               {0.36, 0.22},
                               {0.23, 0.28},
                               {0.33, 0.29},
                               {0.27, 0.4},
                               {0.4, 0.19},
                               {0.41, 0.22},
                               {0.44, 0.16},
                               {0.44, 0.15},
                               {0.33, 0.22}}};
constexpr Spread kVocalFrequency{{{502.77, 137.85},
                                  {511.44, 154.11},
                                  {479.26, 154.15},
                                  {457.65, 157.73},
                                  {448.09, 163.65},
                                  {449.32, 136.38},
                                  {368.9, 133.48},
                                  {398.27, 144.6},
                                  {381.97, 140.94},
                                  {327.4, 105.95},
                                  {334.69, 112.69},
                                  {328.6, 108.35},
                                  {326.5, 97.71},
                                  {333.07, 97.15},
                                  {347.3, 135.11}}};
constexpr Spread kBassEnergy{{{0.223, 0.11},
                              {0.231, 0.109},
                              {0.255, 0.108},
                              {0.226, 0.1},
                              {0.202, 0.099},
                              {0.29, 0.135},
                              {0.221, 0.098},
                              {0.227, 0.099},
                              {0.215, 0.067},
                              {0.236, 0.094},
                              {0.208, 0.09},
                              {0.23, 0.098},
                              {0.241, 0.094},
                              {0.224, 0.09},
                              {0.213, 0.096}}};
constexpr Spread kOtherEnergy{{{0.13, 0.085},
                               {0.148, 0.096},
                               {0.115, 0.067},
                               {0.139, 0.08},
                               {0.152, 0.096},
                               {0.127, 0.073},
                               {0.181, 0.084},
                               {0.19, 0.109},
                               {0.23, 0.1},
                               {0.218, 0.098},
                               {0.209, 0.089},
                               {0.2, 0.082},
                               {0.201, 0.09},
                               {0.194, 0.079},
                               {0.206, 0.081}}};
constexpr std::array<double, 15> kMajor{0.57, 0.64, 0.67, 0.78, 0.88,
                                        0.72, 0.92, 0.85, 0.98, 0.92,
                                        0.96, 0.9,  0.97, 0.96, 0.93};
constexpr std::array<double, 15> kStereoWidth{
    0.255, 0.284, 0.258, 0.258, 0.257, 0.248, 0.262, 0.267,
    0.288, 0.3,   0.269, 0.266, 0.267, 0.267, 0.258};

constexpr std::array<std::array<std::int64_t, 3>, 15> kLikelyGenres{
    {{1015, 1017, 1008},
     {1008, 1017, 1015},
     {1017, 1015, 1008},
     {1017, 1015},
     {1017},
     {1017, 1015},
     {1028},
     {1028, 1003},
     {1003, 1006, 1007},
     {1003, 1006, 1007},
     {1010, 1003},
     {1003, 1010},
     {1003, 1010},
     {1010, 1003},
     {1010, 1003}}};
constexpr std::array<std::array<std::int64_t, 3>, 15> kUnlikelyGenres{
    {{1006, 1007, 1003},
     {},
     {1006, 1007},
     {},
     {},
     {},
     {},
     {},
     {1017, 1015, 1008},
     {1017, 1015, 1008},
     {},
     {},
     {},
     {},
     {1015, 1008, 1017}}};
constexpr std::array<std::array<double, 10>, 15> kSpatialBoost{
    {{0, 0, 1.6, 0, -1.5, 0, 0, 0.5, 0.2, 0},
     {0.2, 2, 2.6, 3, 2.6, 2, 1.6, 2, 2, 0.2},
     {0.5, 1, 0.5, 0.5, 0.5, 3.5, 2.5, 2.5, 2, 3},
     {0, 0, 0.5, -1.5, -1.5, 1, 1.5, 1.5, 3, 3},
     {0.4, 0.4, 0.4, 2.2, 0.4, 1, 0.6, 4.3, 1.8, 0.4},
     {0, 0, 0, -0.4, 0, 0, 0, 3.4, 0, 0},
     {-2, 0.8, 1, 2, 1.6, 1, -1, -1.6, 1.4, 0.2},
     {0, 1, 0.6, 0, 0, 0, -0.3, -0.6, -0.6, -0.2},
     {-1, -0.5, 0, 0.5, 0.2, 0.8, 0.5, -1, -1, -1},
     {0, 0, 1.6, 0, -1.5, 0, -0.4, 1, 0.6, 0},
     {0, 0, 0.5, 1.5, 1, 1, -0.5, -0.5, 1.5, 1.5},
     {1.5, 2, 1, 0.5, 0, 1, -0.5, -1.5, -2, 0},
     {0, 0, 1, 0.4, 0, 0, 1.3, -2.6, -0.4, 0},
     {-0.65, -0.65, -0.15, 0.35, 1.35, -0.05, -0.85, -3.25, -3.25, -2.25},
     {0, 0, 1, 0, -1.5, 0, -1, -2.2, 0.4, 0}}};

class LiteralReader {
public:
  using Lookup = std::function<nlohmann::json(std::string_view)>;

  LiteralReader(std::string_view text, Lookup lookup)
      : text_(text), lookup_(std::move(lookup)) {}

  bool read(nlohmann::json &out, int depth = 0) {
    if (depth > 16 || pos_ >= text_.size()) {
      return false;
    }
    const char c = text_[pos_];
    if (c == '{') {
      return read_object(out, depth);
    }
    if (c == '[') {
      return read_array(out, depth);
    }
    if (c == '"') {
      std::string value;
      const bool ok = read_string(value);
      out = std::move(value);
      return ok;
    }
    if (c == '!') {
      if (pos_ + 1 >= text_.size()) {
        return false;
      }
      out = text_[pos_ + 1] == '0';
      pos_ += 2;
      return true;
    }
    if (c == '-' || c == '.' || (c >= '0' && c <= '9')) {
      return read_number(out);
    }
    const auto name = read_name();
    if (name.empty() || !lookup_) {
      return false;
    }
    out = lookup_(name);
    return out.is_object();
  }

private:
  bool take(char c) {
    if (pos_ < text_.size() && text_[pos_] == c) {
      ++pos_;
      return true;
    }
    return false;
  }

  std::string_view read_name() {
    const std::size_t start = pos_;
    while (pos_ < text_.size() &&
           (text_[pos_] == '_' || text_[pos_] == '$' ||
            (text_[pos_] >= '0' && text_[pos_] <= '9') ||
            (text_[pos_] >= 'a' && text_[pos_] <= 'z') ||
            (text_[pos_] >= 'A' && text_[pos_] <= 'Z'))) {
      ++pos_;
    }
    return text_.substr(start, pos_ - start);
  }

  bool read_string(std::string &out) {
    const std::size_t start = pos_++;
    while (pos_ < text_.size() && text_[pos_] != '"') {
      pos_ += text_[pos_] == '\\' ? 2 : 1;
    }
    if (!take('"')) {
      return false;
    }
    const auto value = nlohmann::json::parse(text_.substr(start, pos_ - start),
                                             nullptr, false);
    if (!value.is_string()) {
      return false;
    }
    out = value.get<std::string>();
    return true;
  }

  bool read_number(nlohmann::json &out) {
    const bool negative = take('-');
    const std::size_t start = pos_;
    while (pos_ < text_.size() &&
           ((text_[pos_] >= '0' && text_[pos_] <= '9') || text_[pos_] == '.' ||
            text_[pos_] == 'e' ||
            (text_[pos_] == '-' && pos_ > start && text_[pos_ - 1] == 'e'))) {
      ++pos_;
    }
    double value = 0.0;
    std::istringstream stream(std::string(text_.substr(start, pos_ - start)));
    stream.imbue(std::locale::classic());
    if (!(stream >> value)) {
      return false;
    }
    value = negative ? -value : value;
    if (std::floor(value) == value && std::abs(value) < 1e9) {
      out = static_cast<std::int64_t>(value);
    } else {
      out = value;
    }
    return true;
  }

  bool read_array(nlohmann::json &out, int depth) {
    out = nlohmann::json::array();
    ++pos_;
    while (!take(']')) {
      nlohmann::json item;
      if ((!out.empty() && !take(',')) || !read(item, depth + 1)) {
        return false;
      }
      out.push_back(std::move(item));
    }
    return true;
  }

  bool read_object(nlohmann::json &out, int depth) {
    out = nlohmann::json::object();
    ++pos_;
    while (!take('}')) {
      std::string key;
      nlohmann::json item;
      if (!out.empty() && !take(',')) {
        return false;
      }
      if (pos_ < text_.size() && text_[pos_] == '"') {
        if (!read_string(key)) {
          return false;
        }
      } else {
        key = read_name();
      }
      if (key.empty() || !take(':') || !read(item, depth + 1)) {
        return false;
      }
      out[key] = std::move(item);
    }
    return true;
  }

  std::string_view text_;
  std::size_t pos_ = 0;
  Lookup lookup_;
};

struct Features {
  std::optional<std::int64_t> genre;
  std::string key;
  std::vector<double> mel;
  std::optional<double> tempo;
  std::optional<double> loudness;
  std::optional<double> chorus_loudness;
  std::optional<double> dynamic_range;
  std::optional<double> stereo_width;
  std::optional<double> rhythm;
  std::optional<double> drum_time;
  std::optional<double> vocal_time;
  std::optional<double> harmonic;
  std::optional<double> drum_energy;
  std::optional<double> vocal_range;
  std::optional<double> vocal_energy;
  std::optional<double> vocal_frequency;
  std::optional<double> bass_energy;
  std::optional<double> other_energy;
};

std::string_view trimmed(std::string_view text) {
  constexpr std::string_view kBlank = " \t\r\n";
  const auto start = text.find_first_not_of(kBlank);
  if (start == std::string_view::npos) {
    return {};
  }
  return text.substr(start, text.find_last_not_of(kBlank) - start + 1);
}

std::optional<double> bounded(const nlohmann::json &obj, const char *key,
                              double low, double high) {
  const auto it = obj.find(key);
  if (it == obj.end() || !it->is_number()) {
    return std::nullopt;
  }
  const double value = it->get<double>();
  if (!std::isfinite(value) || value < low - kSlack || value > high + kSlack) {
    return std::nullopt;
  }
  return value;
}

Features read_features(const nlohmann::json &song) {
  Features out;
  if (const auto it = song.find("genre_id");
      it != song.end() && it->is_number()) {
    const double value = it->get<double>();
    if (std::abs(value) < 1e15 && std::floor(value) == value) {
      out.genre = static_cast<std::int64_t>(value);
    }
  }
  if (const auto it = song.find("key_mode");
      it != song.end() && it->is_string()) {
    out.key = std::string(trimmed(it->get<std::string>()));
  }
  if (const auto it = song.find("mel_spectrogram_32");
      it != song.end() && it->is_array() && it->size() == 32 &&
      std::all_of(it->begin(), it->end(),
                  [](const auto &value) { return value.is_number(); })) {
    out.mel = it->get<std::vector<double>>();
  }
  out.tempo = bounded(song, "repbpm", 30.0, 300.0);
  out.loudness = bounded(song, "loudness_lufs", -40.0, 0.0);
  out.chorus_loudness = bounded(song, "chorus_loudness", -40.0, 0.0);
  out.dynamic_range = bounded(song, "dynamic_range", 0.0, 30.0);
  out.stereo_width = bounded(song, "stereo_width_ratio", 0.0, 1.0);
  out.rhythm = bounded(song, "rhythm_complexity", 0.0, 10.0);
  out.drum_time = bounded(song, "drum_time_ratio", 0.0, 1.0);
  out.vocal_time = bounded(song, "vocal_time_ratio", 0.0, 1.0);
  out.harmonic = bounded(song, "harmonic_intensity_ratio", 0.0, 1.0);
  out.drum_energy = bounded(song, "drum_energy_ratio", 0.0, 1.0);
  out.vocal_range = bounded(song, "vocal_dynamic_range", 0.0, 30.0);
  out.vocal_energy = bounded(song, "vocal_energy_ratio", 0.0, 1.0);
  out.vocal_frequency = bounded(song, "vocal_main_freq", 0.0, 1200.0);
  out.bass_energy = bounded(song, "bass_energy_ratio", 0.0, 1.0);
  out.other_energy = bounded(song, "other_instrument_energy_ratio", 0.0, 1.0);
  return out;
}

int labelled_emotion(std::string_view text) {
  text = trimmed(text);
  for (std::size_t i = 0; i < kEmotions.size(); ++i) {
    if (text == kEmotions[i]) {
      return static_cast<int>(i);
    }
  }
  const auto search = [text](std::span<const Label> labels) {
    std::string_view rest = text;
    while (!rest.empty()) {
      const auto comma = rest.find(',');
      const auto part = trimmed(rest.substr(0, comma));
      for (const auto &[name, emotion] : labels) {
        if (part == name) {
          return emotion;
        }
      }
      rest = comma == std::string_view::npos ? std::string_view{}
                                             : rest.substr(comma + 1);
    }
    return -1;
  };
  const int strong = search(kStrongLabels);
  return strong >= 0 ? strong : search(kWeakLabels);
}

double closeness(double value, double mean, double spread) {
  return std::exp(-0.5 * std::pow((value - mean) / spread, 2.0));
}

double closeness(double value, const std::pair<double, double> &shape) {
  return closeness(value, shape.first, shape.second);
}

double mean_of(const std::vector<double> &values, std::size_t from,
               std::size_t to) {
  double sum = 0.0;
  for (std::size_t i = from; i < to; ++i) {
    sum += values[i];
  }
  return sum / static_cast<double>(to - from);
}

double genre_match(std::size_t emotion, std::int64_t genre) {
  const auto has = [genre](const std::array<std::int64_t, 3> &list) {
    return genre != 0 &&
           std::find(list.begin(), list.end(), genre) != list.end();
  };
  if (has(kLikelyGenres[emotion])) {
    return 1.0;
  }
  return has(kUnlikelyGenres[emotion]) ? 0.1 : 0.4;
}

int scored_emotion(const Features &song) {
  if (song.mel.empty() && !song.tempo) {
    return 0;
  }
  auto rhythm = song.rhythm;
  if (rhythm && *rhythm > 1.0) {
    *rhythm /= 10.0;
  }
  int best = 0;
  double best_score = 0.0;
  for (std::size_t i = 0; i < 15; ++i) {
    double total = 0.0;
    double weight = 0.0;
    const auto add = [&](double share, double match) {
      total += share * match;
      weight += share;
    };
    const auto compare = [&](const std::optional<double> &value, double share,
                             const Spread &table) {
      if (value) {
        add(share, closeness(*value, table[i]));
      }
    };
    if (!song.mel.empty()) {
      add(2.7, 0.75 * closeness(mean_of(song.mel, 24, 32), kHighMel[i]) +
                   0.25 * closeness(mean_of(song.mel, 0, 8), kLowMel[i]));
    }
    compare(song.tempo, 2.5, kTempo);
    if (!song.key.empty()) {
      add(2.0, song.key.ends_with("Major") ? kMajor[i] : 1.0 - kMajor[i]);
    }
    compare(song.loudness, 1.5, kLoudness);
    compare(song.chorus_loudness, 1.5, kChorusLoudness);
    compare(song.dynamic_range, 1.0, kDynamicRange);
    if (song.genre) {
      add(0.5, genre_match(i, *song.genre));
    }
    if (song.stereo_width) {
      add(0.2, closeness(*song.stereo_width, kStereoWidth[i], 0.08));
    }
    compare(rhythm, 2.0, kRhythm);
    compare(song.drum_time, 1.5, kDrumTime);
    compare(song.vocal_time, 1.5, kVocalTime);
    compare(song.harmonic, 1.0, kHarmonic);
    compare(song.drum_energy, 2.0, kDrumEnergy);
    compare(song.vocal_range, 1.0, kVocalRange);
    compare(song.vocal_energy, 1.0, kVocalEnergy);
    compare(song.vocal_frequency, 0.5, kVocalFrequency);
    compare(song.bass_energy, 0.5, kBassEnergy);
    compare(song.other_energy, 0.5, kOtherEnergy);
    const double score = total / weight;
    if (best == 0 || score > best_score) {
      best = static_cast<int>(i) + 1;
      best_score = score;
    }
  }
  return best;
}

int genre_family(const std::optional<std::int64_t> &genre) {
  if (genre) {
    for (const auto &[id, family] : kGenreFamilies) {
      if (id == *genre) {
        return family;
      }
    }
  }
  return 0;
}

bool enabled(const nlohmann::json &root, const char *key) {
  const auto it = root.find(key);
  return it != root.end() && it->is_object() && j_bool(*it, "on", false);
}

void adjust(nlohmann::json &obj, const char *key, double scale, double offset,
            double low, double high) {
  if (const auto it = obj.find(key); it != obj.end() && it->is_number()) {
    *it = std::clamp(it->get<double>() * scale + offset, low, high);
  }
}

void shape_for_spatial(nlohmann::json &root, int emotion) {
  for (const char *key : {"se", "dly", "cmp", "bt", "rotate"}) {
    root.erase(key);
  }
  std::array<double, 10> gains{};
  if (enabled(root, "eq") && root["eq"].contains("eqs") &&
      root["eq"]["eqs"].is_array()) {
    const auto &eqs = root["eq"]["eqs"];
    for (std::size_t i = 0; i < std::min(gains.size(), eqs.size()); ++i) {
      gains[i] = eqs[i].is_number() ? eqs[i].get<double>() : 0.0;
    }
  }
  if (emotion > 0) {
    const auto &boost = kSpatialBoost[static_cast<std::size_t>(emotion - 1)];
    for (std::size_t i = 0; i < gains.size(); ++i) {
      gains[i] = std::clamp(gains[i] + 0.3 * boost[i], -12.0, 12.0);
    }
  }
  root["eq"] = {{"on", true}, {"eqs", gains}};
  if (!enabled(root, "rvb")) {
    return;
  }
  auto &reverb = root["rvb"];
  if (reverb.contains("rvb") && reverb["rvb"].is_object()) {
    adjust(reverb["rvb"], "dtime", 1.15, 0.0, 0.0, 10.0);
    adjust(reverb["rvb"], "rshape", 1.0, 10.0, 0.0, 100.0);
    adjust(reverb["rvb"], "diffusion", 1.0, 10.0, 0.0, 100.0);
  }
  if (reverb.contains("ol") && reverb["ol"].is_object()) {
    adjust(reverb["ol"], "rvb", 1.0, 1.5, -96.3, 0.0);
    adjust(reverb["ol"], "dry", 1.0, 0.0, -96.3, 0.0);
  }
}

}

Result<std::string> extract_emotion_presets(std::string_view script) {
  const auto marker = script.find("\"romantic:pop-family\":");
  const auto start = marker == std::string_view::npos
                         ? std::string_view::npos
                         : script.rfind("={\"", marker);
  if (start == std::string_view::npos) {
    return make_error(Errc::NotFound, "Emotion presets not found");
  }
  const auto lookup = [script, start](std::string_view name) {
    const std::string target = std::string(name) + "={";
    auto at = script.rfind(target, start);
    while (at != std::string_view::npos && at > 0 && script[at - 1] != ',' &&
           script[at - 1] != ' ' && script[at - 1] != ';') {
      at = script.rfind(target, at - 1);
    }
    nlohmann::json value;
    if (at == std::string_view::npos ||
        !LiteralReader(script.substr(at + name.size() + 1), {}).read(value)) {
      return nlohmann::json{};
    }
    return value;
  };
  nlohmann::json all;
  if (!LiteralReader(script.substr(start + 1), lookup).read(all)) {
    return make_error(Errc::JsonParseError, "Emotion presets are invalid");
  }
  nlohmann::json out = nlohmann::json::object();
  for (const char *emotion : kEmotions) {
    for (const char *family : kFamilies) {
      const std::string key = std::string(emotion) + ":" + family;
      const auto it = all.find(key);
      if (it == all.end() || !it->is_object()) {
        return make_error(Errc::NotFound, "Emotion preset is missing");
      }
      auto &kept = out[key] = nlohmann::json::object();
      for (const char *module : kModules) {
        if (enabled(*it, module)) {
          kept[module] = (*it)[module];
        }
      }
    }
  }
  return out.dump();
}

Result<EmotionEffect> compose_emotion_effect(std::string_view song_json,
                                             std::string_view presets_json,
                                             bool spatial) {
  const auto song = nlohmann::json::parse(song_json, nullptr, false);
  const auto presets = nlohmann::json::parse(presets_json, nullptr, false);
  if (!song.is_object() || !presets.is_object()) {
    return make_error(Errc::JsonParseError, "Emotion JSON is invalid");
  }
  const auto features = read_features(song);
  EmotionEffect out;
  if (const auto it = song.find("emotion_label");
      it != song.end() && it->is_string()) {
    out.emotion = labelled_emotion(it->get<std::string>());
  } else {
    out.emotion = -1;
  }
  if (out.emotion < 0) {
    out.emotion = scored_emotion(features);
  }
  const std::string key =
      std::string(kEmotions[static_cast<std::size_t>(out.emotion)]) + ":" +
      kFamilies[static_cast<std::size_t>(genre_family(features.genre))];
  const auto it = presets.find(key);
  if (it == presets.end() || !it->is_object()) {
    return make_error(Errc::NotFound, "Emotion preset is missing");
  }
  auto root = *it;
  if (features.chorus_loudness && *features.chorus_loudness > -6.0 + kSlack &&
      enabled(root, "se")) {
    root["se"]["sshaper"] = false;
  }
  if (spatial) {
    shape_for_spatial(root, out.emotion);
  }
  nlohmann::json wrapped;
  wrapped["aev2"] = std::move(root);
  out.parameters = wrapped.dump();
  return out;
}

}
