#pragma once

#include <memory>
#include <string>
#include <vector>

class MediaSession;
namespace Equalizer { struct Settings; }
namespace b_music_base_ncm::audio { struct EffectPreset; }

namespace AudioOutput {

    struct Envelope {
        std::vector<double> times;
        std::vector<double> values;
    };

    enum class Filter { None, HighPass, LowPass };

    struct Shape {
        Envelope volume;
        Filter filter = Filter::None;
        Envelope cutoff;
        Envelope tempo;
    };

    bool open();
    void close();
    void revive();
    int sampleRate();
    void attach(std::shared_ptr<MediaSession> session);
    void detach(const MediaSession* session);
    void setVolume(float volume);
    void setFade(bool enabled);
    void setBalance(bool enabled);
    void setEffect(std::shared_ptr<const b_music_base_ncm::audio::EffectPreset> preset);
    void setEqualizer(const Equalizer::Settings& settings);
    void setSpeed(double speed);
    double lag();
    void blend(std::shared_ptr<MediaSession> next, double startMs, Shape outgoing, Shape incoming);
    bool blending();
    void handover();
    void unblend();
    bool faded();
    std::vector<std::string> devices();

    void setDevice(const std::string& name);
}
