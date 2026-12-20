#pragma once

#include <esp_err.h>
#include <esp_codec_dev.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

// Audio codec manager for Tab5 (ES8388 speaker + ES7210 microphones).
// The audio path is closed at boot. `play()` opens it, and the play task closes it when the
// sound ends. Thus the codec, the I2S clocks and the speaker amp have power only during a
// sound.
class AudioManager {
public:
    static AudioManager& getInstance();

    // Open the audio path: I2S channels, codec devices, speaker amp.
    esp_err_t init();

    // Close the audio path. The next `play()` opens it again.
    esp_err_t deinit();

    // True while the audio path is open.
    bool isAvailable() const { return initialized_.load(); }
    bool hasSpeaker() const { return speaker_ready_.load(); }
    bool hasMicrophones() const { return mic_ready_.load(); }

    esp_err_t setSpeakerVolume(uint8_t volume);
    uint8_t getSpeakerVolume() const { return speaker_volume_; }

    // Play interleaved PCM samples (stereo, 16-bit, 48 kHz). The function opens the audio
    // path when it is closed.
    esp_err_t play(const std::vector<int16_t>& data, bool async = true);

private:
    AudioManager() = default;
    ~AudioManager() = default;

    // Opens the audio path when it is closed.
    esp_err_t ensureReady();

    esp_err_t playBlocking(const std::vector<int16_t>& data);
    esp_err_t playBlockingMutable(std::vector<int16_t>& data);
    static void playTask(void* arg);

    std::atomic<bool> initialized_{false};
    std::atomic<bool> speaker_ready_{false};
    std::atomic<bool> mic_ready_{false};
    std::atomic<bool> playing_{false};
    uint8_t speaker_volume_ = 60;

    std::mutex play_mutex_;
    std::vector<int16_t> play_buffer_;
};
