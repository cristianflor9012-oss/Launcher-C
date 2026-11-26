#pragma once

#include "core/Config.hpp"
#include <SDL3/SDL.h>
#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <glm/glm.hpp>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include <vorbis/vorbisfile.h>

namespace mc {

enum class SoundCategory { Master, Music, SFX, Ambient };
enum class MusicContext { Menu, Survival, Creative, Underwater, Nether, End, EndDragon, Custom };

struct SoundEntry {
    std::string name; // relative to sounds/, without .ogg (e.g. "dig/grass1")
    float volume = 1.0f;
    float pitch = 1.0f;
    int weight = 1;
    bool stream = false;
    bool isEventRedirect = false;
};

struct SoundEventDef {
    std::vector<SoundEntry> sounds;
};

struct MusicTrackInfo {
    std::string relPath;     // e.g. "music/game/sweden" or "records/pigstep"
    std::string title;       // Pretty title, e.g. "Sweden" / "Disc: Pigstep"
    std::string category;    // "Game", "Creative", "Menu", "Nether", "End", "Water", "Disc"
};

class SoundEngine {
public:
    SoundEngine() = default;
    ~SoundEngine() { shutdown(); }

    SoundEngine(const SoundEngine&) = delete;
    SoundEngine& operator=(const SoundEngine&) = delete;

    bool init(const std::filesystem::path& mcAssetsDir, GameConfig* config);
    void shutdown();

    void update(float dt, const glm::vec3& listenerPos, const glm::vec3& listenerForward,
                const glm::vec3& listenerRight, MusicContext ctx, const std::string& biomeMusicEvent = "");

    // Play a sound event from sounds.json (e.g. "block.grass.break", "ui.button.click")
    void playEvent(const std::string& eventName, const glm::vec3& pos = glm::vec3(0.0f),
                   bool positional = false, float volScale = 1.0f, float pitchScale = 1.0f,
                   SoundCategory cat = SoundCategory::SFX, int depth = 0);

    // Play any raw .ogg sound relative to assets/minecraft/sounds/ (without or with .ogg)
    void playRawSound(const std::string& relPath, const glm::vec3& pos = glm::vec3(0.0f),
                      bool positional = false, float volScale = 1.0f, float pitchScale = 1.0f,
                      SoundCategory cat = SoundCategory::SFX);

    // Music streaming controls
    void playMusicTrack(const std::string& relPath, const std::string& displayTitle = "");
    void playNextMusic(MusicContext ctx, const std::string& biomeMusicEvent = "");
    void stopMusic();
    void togglePauseMusic();

    bool isMusicPaused() const { return musicPaused_.load(); }
    bool isMusicPlaying() const { return musicActive_.load(); }
    std::string currentMusicTitle() const;
    std::string currentMusicPath() const;
    float nowPlayingToastAlpha() const;

    const std::vector<MusicTrackInfo>& allMusicTracks() const { return allMusicTracks_; }
    const std::vector<std::string>& allSoundPaths() const { return allSoundPaths_; }
    size_t eventCount() const { return events_.size(); }

private:
    struct DecodedPCM {
        int sampleRate = 48000;
        int channels = 1;
        std::vector<float> samples; // interleaved
    };

    struct ActiveVoice {
        std::shared_ptr<DecodedPCM> pcm;
        double framePos = 0.0;
        double step = 1.0;
        float gainL = 1.0f;
        float gainR = 1.0f;
        bool active = true;
    };

    struct MusicCommand {
        bool hasNewTrack = false;
        bool stopRequested = false;
        std::filesystem::path filePath;
        float trackVolume = 0.65f;
    };

    std::filesystem::path soundsDir_;
    GameConfig* config_ = nullptr;
    SDL_AudioStream* stream_ = nullptr;
    bool sdlAudioInit_ = false;

    std::unordered_map<std::string, SoundEventDef> events_;
    std::vector<MusicTrackInfo> allMusicTracks_;
    std::vector<std::string> allSoundPaths_;

    std::mutex cacheMutex_;
    std::unordered_map<std::string, std::shared_ptr<DecodedPCM>> pcmCache_;

    std::mutex voiceMutex_;
    std::vector<ActiveVoice> voices_;

    // Pre-allocated scratch buffer for SDL audio callback
    std::vector<float> callbackScratch_;

    // Background music decoder thread + resampled 48kHz stereo ring buffer
    std::thread musicThread_;
    std::atomic<bool> stopMusicThread_{false};
    std::mutex musicCmdMutex_;
    std::condition_variable musicCmdCv_;
    MusicCommand pendingMusicCmd_;

    std::mutex musicRingMutex_;
    std::vector<float> musicRingL_;
    std::vector<float> musicRingR_;
    size_t ringRead_ = 0;
    size_t ringWrite_ = 0;
    size_t ringCount_ = 0;
    float musicTrackVolume_ = 0.65f;
    float musicFadeGain_ = 0.0f;
    bool musicEofReached_ = false;

    mutable std::mutex metaMutex_;
    std::string cachedMusicTitle_;
    std::string cachedMusicPath_;
    std::atomic<bool> musicActive_{false};
    std::atomic<bool> musicPaused_{false};
    std::atomic<bool> musicFinishedFlag_{false};
    float musicIdleTimer_ = 2.0f;
    float toastTimer_ = 0.0f;
    MusicContext lastContext_ = MusicContext::Menu;
    std::string lastTrackPath_;

    glm::vec3 listenerPos_{0.0f};
    glm::vec3 listenerRight_{1.0f, 0.0f, 0.0f};

    static void SDLCALL audioCallback(void* userdata, SDL_AudioStream* stream, int additionalAmount, int totalAmount);
    void mixAudio(float* outStereo, int frameCount);
    void musicDecoderLoop();
    void clearMusicRingLocked();
    std::shared_ptr<DecodedPCM> loadOrCachePCM(const std::string& relPath);

    static std::string prettifyTrackTitle(const std::string& relPath);
    static std::string categorizeTrack(const std::string& relPath);
    void scanAllAudioFiles();
    void loadSoundsJson(const std::filesystem::path& jsonPath);
};

} // namespace mc
