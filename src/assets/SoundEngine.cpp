#include "assets/SoundEngine.hpp"
#include "core/Logger.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <random>

namespace mc {

namespace {
constexpr int OUTPUT_RATE = 48000;
constexpr int MAX_ACTIVE_VOICES = 48;
constexpr size_t MAX_CACHED_SOUNDS = 512;
constexpr size_t MUSIC_RING_CAPACITY = 131072; // ~2.73s at 48kHz stereo

std::mt19937& audioRng() {
    static thread_local std::mt19937 rng{std::random_device{}()};
    return rng;
}

inline float sanitizeSample(float s) {
    return std::isfinite(s) ? s : 0.0f;
}
} // namespace

bool SoundEngine::init(const std::filesystem::path& mcAssetsDir, GameConfig* config) {
    config_ = config;
    soundsDir_ = mcAssetsDir / "sounds";

    loadSoundsJson(mcAssetsDir / "sounds.json");
    scanAllAudioFiles();

    callbackScratch_.assign(8192 * 2, 0.0f);
    musicRingL_.assign(MUSIC_RING_CAPACITY, 0.0f);
    musicRingR_.assign(MUSIC_RING_CAPACITY, 0.0f);
    ringRead_ = 0;
    ringWrite_ = 0;
    ringCount_ = 0;
    musicFadeGain_ = 0.0f;
    musicEofReached_ = false;

    stopMusicThread_.store(false);
    musicThread_ = std::thread(&SoundEngine::musicDecoderLoop, this);

    if (!SDL_WasInit(SDL_INIT_AUDIO)) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            Logger::warn(std::string("SDL_InitSubSystem(SDL_INIT_AUDIO) failed: ") + SDL_GetError());
            return false;
        }
        sdlAudioInit_ = true;
    }

    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_F32;
    spec.channels = 2;
    spec.freq = OUTPUT_RATE;

    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &SoundEngine::audioCallback, this);
    if (!stream_) {
        Logger::warn(std::string("SDL_OpenAudioDeviceStream failed: ") + SDL_GetError());
        return false;
    }
    SDL_ResumeAudioStreamDevice(stream_);

    Logger::info("SoundEngine ready: " + std::to_string(events_.size()) + " sound events, " +
                 std::to_string(allMusicTracks_.size()) + " music/disc tracks, " +
                 std::to_string(allSoundPaths_.size()) + " total .ogg files");
    return true;
}

void SoundEngine::shutdown() {
    if (stream_) {
        SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }
    if (musicThread_.joinable()) {
        stopMusicThread_.store(true);
        musicCmdCv_.notify_all();
        musicThread_.join();
    }
    {
        std::lock_guard<std::mutex> lock(musicRingMutex_);
        clearMusicRingLocked();
        musicRingL_.clear();
        musicRingR_.clear();
    }
    {
        std::lock_guard<std::mutex> lock(voiceMutex_);
        voices_.clear();
    }
    {
        std::lock_guard<std::mutex> lock(cacheMutex_);
        pcmCache_.clear();
    }
    if (sdlAudioInit_) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        sdlAudioInit_ = false;
    }
}

void SoundEngine::clearMusicRingLocked() {
    ringRead_ = 0;
    ringWrite_ = 0;
    ringCount_ = 0;
    musicFadeGain_ = 0.0f;
    musicEofReached_ = false;
}

void SoundEngine::loadSoundsJson(const std::filesystem::path& jsonPath) {
    events_.clear();
    if (!std::filesystem::is_regular_file(jsonPath)) return;
    try {
        std::ifstream in(jsonPath);
        nlohmann::json j;
        in >> j;
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (!it.value().is_object() || !it.value().contains("sounds")) continue;
            SoundEventDef def;
            for (const auto& s : it.value()["sounds"]) {
                SoundEntry entry;
                if (s.is_string()) {
                    entry.name = s.get<std::string>();
                } else if (s.is_object()) {
                    entry.name = s.value("name", "");
                    entry.volume = s.value("volume", 1.0f);
                    entry.pitch = s.value("pitch", 1.0f);
                    entry.weight = std::max(1, s.value("weight", 1));
                    entry.stream = s.value("stream", false);
                    entry.isEventRedirect = (s.value("type", "file") == "event");
                }
                if (!entry.name.empty()) {
                    if (entry.name.rfind("minecraft:", 0) == 0) {
                        entry.name = entry.name.substr(10);
                    }
                    def.sounds.push_back(std::move(entry));
                }
            }
            if (!def.sounds.empty()) {
                events_[it.key()] = std::move(def);
            }
        }
    } catch (const std::exception& e) {
        Logger::warn(std::string("Failed parsing sounds.json: ") + e.what());
    }
}

std::string SoundEngine::prettifyTrackTitle(const std::string& relPath) {
    std::filesystem::path p(relPath);
    std::string stem = p.stem().string();
    std::string out;
    bool cap = true;
    for (char c : stem) {
        if (c == '_' || c == '-') {
            out.push_back(' ');
            cap = true;
        } else {
            out.push_back(cap ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c);
            cap = false;
        }
    }
    if (relPath.rfind("records/", 0) == 0) {
        return "Disc: " + out;
    }
    return out;
}

std::string SoundEngine::categorizeTrack(const std::string& relPath) {
    if (relPath.rfind("records/", 0) == 0) return "Disc";
    if (relPath.rfind("music/menu/", 0) == 0) return "Menu";
    if (relPath.rfind("music/game/creative/", 0) == 0) return "Creative";
    if (relPath.rfind("music/game/nether/", 0) == 0) return "Nether";
    if (relPath.rfind("music/game/end/", 0) == 0) return "End";
    if (relPath.rfind("music/game/water/", 0) == 0) return "Water";
    if (relPath.rfind("music/game/swamp/", 0) == 0) return "Swamp";
    return "Overworld";
}

void SoundEngine::scanAllAudioFiles() {
    allMusicTracks_.clear();
    allSoundPaths_.clear();
    if (!std::filesystem::is_directory(soundsDir_)) return;

    for (const auto& entry : std::filesystem::recursive_directory_iterator(soundsDir_)) {
        if (!entry.is_regular_file()) continue;
        if (entry.path().extension() != ".ogg") continue;
        std::string rel = std::filesystem::relative(entry.path(), soundsDir_).generic_string();
        std::string noExt = rel.substr(0, rel.size() - 4);
        allSoundPaths_.push_back(noExt);

        if (noExt.rfind("music/", 0) == 0 || noExt.rfind("records/", 0) == 0) {
            MusicTrackInfo info;
            info.relPath = noExt;
            info.title = prettifyTrackTitle(noExt);
            info.category = categorizeTrack(noExt);
            allMusicTracks_.push_back(std::move(info));
        }
    }

    std::sort(allSoundPaths_.begin(), allSoundPaths_.end());
    std::sort(allMusicTracks_.begin(), allMusicTracks_.end(), [](const MusicTrackInfo& a, const MusicTrackInfo& b) {
        if (a.category != b.category) return a.category < b.category;
        return a.title < b.title;
    });
}

std::shared_ptr<SoundEngine::DecodedPCM> SoundEngine::loadOrCachePCM(const std::string& relPath) {
    std::string key = relPath;
    if (key.size() > 4 && key.substr(key.size() - 4) == ".ogg") key.resize(key.size() - 4);

    {
        std::lock_guard<std::mutex> lock(cacheMutex_);
        auto it = pcmCache_.find(key);
        if (it != pcmCache_.end()) return it->second;
    }

    std::filesystem::path fullPath = soundsDir_ / (key + ".ogg");
    if (!std::filesystem::is_regular_file(fullPath)) return nullptr;

    OggVorbis_File vf{};
    if (ov_fopen(fullPath.c_str(), &vf) != 0) return nullptr;

    vorbis_info* vi = ov_info(&vf, -1);
    if (!vi || vi->channels <= 0 || vi->rate <= 0) {
        ov_clear(&vf);
        return nullptr;
    }

    auto pcm = std::make_shared<DecodedPCM>();
    pcm->sampleRate = static_cast<int>(vi->rate);
    pcm->channels = std::min(2, vi->channels);

    int currentSection = 0;
    float** channelsPtr = nullptr;
    while (true) {
        long samplesRead = ov_read_float(&vf, &channelsPtr, 2048, &currentSection);
        if (samplesRead == OV_HOLE) continue;
        if (samplesRead <= 0) break;
        size_t oldSz = pcm->samples.size();
        pcm->samples.resize(oldSz + static_cast<size_t>(samplesRead) * static_cast<size_t>(pcm->channels));
        for (long i = 0; i < samplesRead; ++i) {
            if (pcm->channels == 1) {
                pcm->samples[oldSz + static_cast<size_t>(i)] = sanitizeSample(channelsPtr[0][i]);
            } else {
                pcm->samples[oldSz + static_cast<size_t>(i) * 2 + 0] = sanitizeSample(channelsPtr[0][i]);
                pcm->samples[oldSz + static_cast<size_t>(i) * 2 + 1] = sanitizeSample((vi->channels >= 2) ? channelsPtr[1][i] : channelsPtr[0][i]);
            }
        }
    }
    ov_clear(&vf);

    if (pcm->samples.empty()) return nullptr;

    {
        std::lock_guard<std::mutex> lock(cacheMutex_);
        if (pcmCache_.size() >= MAX_CACHED_SOUNDS) {
            pcmCache_.erase(pcmCache_.begin());
        }
        pcmCache_[key] = pcm;
    }
    return pcm;
}

void SoundEngine::playEvent(const std::string& eventName, const glm::vec3& pos, bool positional,
                            float volScale, float pitchScale, SoundCategory cat, int depth) {
    if (!stream_ || depth > 5) return;
    auto it = events_.find(eventName);
    if (it == events_.end() || it->second.sounds.empty()) return;

    const auto& list = it->second.sounds;
    int totalWeight = 0;
    for (const auto& s : list) totalWeight += s.weight;
    if (totalWeight <= 0) return;

    std::uniform_int_distribution<int> dist(0, totalWeight - 1);
    int r = dist(audioRng());
    const SoundEntry* chosen = &list[0];
    for (const auto& s : list) {
        if (r < s.weight) {
            chosen = &s;
            break;
        }
        r -= s.weight;
    }

    if (chosen->isEventRedirect) {
        playEvent(chosen->name, pos, positional, volScale * chosen->volume, pitchScale * chosen->pitch, cat, depth + 1);
        return;
    }

    std::uniform_real_distribution<float> jitter(0.92f, 1.08f);
    playRawSound(chosen->name, pos, positional, volScale * chosen->volume,
                 pitchScale * chosen->pitch * jitter(audioRng()), cat);
}

void SoundEngine::playRawSound(const std::string& relPath, const glm::vec3& pos, bool positional,
                               float volScale, float pitchScale, SoundCategory cat) {
    if (!stream_) return;
    auto pcm = loadOrCachePCM(relPath);
    if (!pcm) return;

    float catGain = 1.0f;
    if (config_) {
        catGain = config_->masterVolume;
        if (cat == SoundCategory::SFX) catGain *= config_->sfxVolume;
        else if (cat == SoundCategory::Ambient) catGain *= config_->ambientVolume;
        else if (cat == SoundCategory::Music) catGain *= config_->musicVolume;
    }

    float gainL = volScale * catGain;
    float gainR = volScale * catGain;

    if (positional) {
        glm::vec3 diff = pos - listenerPos_;
        float d = glm::length(diff);
        constexpr float maxDist = 20.0f;
        if (d > maxDist) return;
        float atten = 1.0f - (d / maxDist);
        atten = atten * atten;
        float pan = 0.0f;
        if (d > 0.2f) {
            pan = std::clamp(glm::dot(diff / d, listenerRight_), -1.0f, 1.0f);
        }
        float leftPan = std::sqrt(0.5f * (1.0f - pan));
        float rightPan = std::sqrt(0.5f * (1.0f + pan));
        gainL *= atten * leftPan * 1.25f;
        gainR *= atten * rightPan * 1.25f;
    }

    if (gainL < 0.002f && gainR < 0.002f) return;

    ActiveVoice v;
    v.pcm = std::move(pcm);
    v.framePos = 0.0;
    v.step = (static_cast<double>(v.pcm->sampleRate) / static_cast<double>(OUTPUT_RATE)) *
             std::clamp(static_cast<double>(pitchScale), 0.25, 3.0);
    v.gainL = gainL;
    v.gainR = gainR;
    v.active = true;

    std::lock_guard<std::mutex> lock(voiceMutex_);
    if (voices_.size() >= MAX_ACTIVE_VOICES) {
        voices_.erase(voices_.begin());
    }
    voices_.push_back(std::move(v));
}

void SoundEngine::musicDecoderLoop() {
    OggVorbis_File vf{};
    bool opened = false;
    int srcRate = 44100;
    int srcChannels = 2;

    std::vector<float> srcBufL;
    std::vector<float> srcBufR;
    size_t srcPos = 0;
    double resampleFrac = 0.0;
    float prevL = 0.0f, prevR = 0.0f;
    float curL = 0.0f, curR = 0.0f;
    bool hasSample = false;

    std::vector<float> outL(2048);
    std::vector<float> outR(2048);

    auto closeStream = [&]() {
        if (opened) {
            ov_clear(&vf);
            opened = false;
        }
        srcBufL.clear();
        srcBufR.clear();
        srcPos = 0;
        resampleFrac = 0.0;
        hasSample = false;
    };

    auto refillSrc = [&]() -> bool {
        if (!opened) return false;
        while (true) {
            float** channelsPtr = nullptr;
            int section = 0;
            long n = ov_read_float(&vf, &channelsPtr, 2048, &section);
            if (n == OV_HOLE) continue;
            if (n <= 0) {
                closeStream();
                std::lock_guard<std::mutex> rlock(musicRingMutex_);
                musicEofReached_ = true;
                return false;
            }
            vorbis_info* vi = ov_info(&vf, -1);
            int ch = (vi && vi->channels > 0) ? vi->channels : srcChannels;
            srcBufL.resize(static_cast<size_t>(n));
            srcBufR.resize(static_cast<size_t>(n));
            for (long i = 0; i < n; ++i) {
                srcBufL[static_cast<size_t>(i)] = sanitizeSample(channelsPtr[0][i]);
                srcBufR[static_cast<size_t>(i)] = sanitizeSample((ch >= 2) ? channelsPtr[1][i] : channelsPtr[0][i]);
            }
            srcPos = 0;
            return true;
        }
    };

    auto popSrcSample = [&](float& l, float& r) -> bool {
        if (srcPos >= srcBufL.size()) {
            if (!refillSrc()) return false;
        }
        l = srcBufL[srcPos];
        r = srcBufR[srcPos];
        srcPos++;
        return true;
    };

    while (!stopMusicThread_.load()) {
        MusicCommand cmd{};
        bool gotCmd = false;
        {
            std::unique_lock<std::mutex> lock(musicCmdMutex_);
            if (!opened && !pendingMusicCmd_.hasNewTrack && !pendingMusicCmd_.stopRequested) {
                musicCmdCv_.wait(lock, [&] {
                    return stopMusicThread_.load() || pendingMusicCmd_.hasNewTrack || pendingMusicCmd_.stopRequested;
                });
            }
            if (stopMusicThread_.load()) break;
            if (pendingMusicCmd_.hasNewTrack || pendingMusicCmd_.stopRequested) {
                cmd = std::move(pendingMusicCmd_);
                pendingMusicCmd_ = MusicCommand{};
                gotCmd = true;
            }
        }

        if (gotCmd) {
            closeStream();
            {
                std::lock_guard<std::mutex> rlock(musicRingMutex_);
                clearMusicRingLocked();
                if (cmd.hasNewTrack) {
                    musicTrackVolume_ = cmd.trackVolume;
                }
            }
            if (cmd.stopRequested && !cmd.hasNewTrack) {
                musicActive_.store(false);
                continue;
            }
            if (cmd.hasNewTrack) {
                if (std::filesystem::is_regular_file(cmd.filePath) &&
                    ov_fopen(cmd.filePath.c_str(), &vf) == 0) {
                    vorbis_info* vi = ov_info(&vf, -1);
                    if (vi && vi->rate > 0 && vi->channels > 0) {
                        opened = true;
                        srcRate = static_cast<int>(vi->rate);
                        srcChannels = vi->channels;
                        resampleFrac = 0.0;
                        hasSample = popSrcSample(prevL, prevR) && popSrcSample(curL, curR);
                        if (!hasSample) {
                            closeStream();
                            std::lock_guard<std::mutex> rlock(musicRingMutex_);
                            musicEofReached_ = true;
                        }
                    } else {
                        ov_clear(&vf);
                    }
                } else {
                    musicActive_.store(false);
                }
            }
        }

        if (!opened || !hasSample) continue;

        size_t freeSpace = 0;
        {
            std::lock_guard<std::mutex> rlock(musicRingMutex_);
            freeSpace = MUSIC_RING_CAPACITY - ringCount_;
        }

        if (freeSpace < 1024) {
            std::unique_lock<std::mutex> lock(musicCmdMutex_);
            musicCmdCv_.wait_for(lock, std::chrono::milliseconds(15), [&] {
                return stopMusicThread_.load() || pendingMusicCmd_.hasNewTrack || pendingMusicCmd_.stopRequested;
            });
            continue;
        }

        size_t toGen = std::min<size_t>(2048, freeSpace);
        double step = static_cast<double>(srcRate) / static_cast<double>(OUTPUT_RATE);
        size_t generated = 0;

        for (size_t f = 0; f < toGen; ++f) {
            while (resampleFrac >= 1.0) {
                prevL = curL;
                prevR = curR;
                if (!popSrcSample(curL, curR)) {
                    hasSample = false;
                    break;
                }
                resampleFrac -= 1.0;
            }
            if (!hasSample) break;

            float frac = static_cast<float>(resampleFrac);
            outL[generated] = prevL + (curL - prevL) * frac;
            outR[generated] = prevR + (curR - prevR) * frac;
            generated++;
            resampleFrac += step;
        }

        if (generated > 0) {
            std::lock_guard<std::mutex> rlock(musicRingMutex_);
            for (size_t i = 0; i < generated; ++i) {
                musicRingL_[ringWrite_] = outL[i];
                musicRingR_[ringWrite_] = outR[i];
                ringWrite_ = (ringWrite_ + 1) % MUSIC_RING_CAPACITY;
            }
            ringCount_ += generated;
        }
    }

    closeStream();
}

void SoundEngine::playMusicTrack(const std::string& relPath, const std::string& displayTitle) {
    std::string norm = relPath;
    if (norm.size() > 4 && norm.substr(norm.size() - 4) == ".ogg") norm.resize(norm.size() - 4);
    std::filesystem::path full = soundsDir_ / (norm + ".ogg");
    if (!std::filesystem::is_regular_file(full)) return;

    float vol = 0.65f;
    for (const auto& [evName, ev] : events_) {
        if (evName.rfind("music", 0) == 0) {
            for (const auto& s : ev.sounds) {
                if (s.name == norm) {
                    vol = std::max(0.4f, s.volume);
                    break;
                }
            }
        }
    }

    std::string finalTitle = displayTitle.empty() ? prettifyTrackTitle(norm) : displayTitle;
    {
        std::lock_guard<std::mutex> mlock(metaMutex_);
        cachedMusicTitle_ = finalTitle;
        cachedMusicPath_ = norm;
    }

    {
        std::lock_guard<std::mutex> lock(musicCmdMutex_);
        pendingMusicCmd_.hasNewTrack = true;
        pendingMusicCmd_.stopRequested = false;
        pendingMusicCmd_.filePath = full;
        pendingMusicCmd_.trackVolume = vol;
    }
    musicPaused_.store(false);
    musicFinishedFlag_.store(false);
    musicActive_.store(true);
    musicCmdCv_.notify_all();

    lastTrackPath_ = norm;
    toastTimer_ = 4.5f;
    Logger::info("Now playing music: " + finalTitle + " (" + norm + ")");
}

void SoundEngine::playNextMusic(MusicContext ctx, const std::string& biomeMusicEvent) {
    lastContext_ = ctx;
    std::string eventKey = "music.game";
    if (ctx == MusicContext::Menu) eventKey = "music.menu";
    else if (ctx == MusicContext::Underwater) eventKey = "music.under_water";
    else if (ctx == MusicContext::Creative) eventKey = "music.creative";
    else if (ctx == MusicContext::EndDragon) eventKey = "music.dragon";
    else if (ctx == MusicContext::End) eventKey = "music.end";
    else if (ctx == MusicContext::Nether) {
        if (!biomeMusicEvent.empty() && events_.count(biomeMusicEvent) && !events_.at(biomeMusicEvent).sounds.empty()) {
            eventKey = biomeMusicEvent;
        } else {
            eventKey = "music.nether.nether_wastes";
        }
    } else if (!biomeMusicEvent.empty() && events_.count(biomeMusicEvent) && !events_.at(biomeMusicEvent).sounds.empty()) {
        eventKey = biomeMusicEvent;
    }

    const SoundEventDef* ev = nullptr;
    auto it = events_.find(eventKey);
    if (it != events_.end() && !it->second.sounds.empty()) {
        ev = &it->second;
    } else if (ctx == MusicContext::Nether && events_.count("music.nether.nether_wastes") &&
               !events_.at("music.nether.nether_wastes").sounds.empty()) {
        ev = &events_.at("music.nether.nether_wastes");
    } else if ((ctx == MusicContext::End || ctx == MusicContext::EndDragon) && events_.count("music.end") &&
               !events_.at("music.end").sounds.empty()) {
        ev = &events_.at("music.end");
    } else if (events_.count("music.game")) {
        ev = &events_.at("music.game");
    }

    if (ev && !ev->sounds.empty()) {
        int totalWeight = 0;
        for (const auto& s : ev->sounds) totalWeight += s.weight;
        for (int attempt = 0; attempt < 5; ++attempt) {
            std::uniform_int_distribution<int> dist(0, std::max(0, totalWeight - 1));
            int r = dist(audioRng());
            const SoundEntry* chosen = &ev->sounds[0];
            for (const auto& s : ev->sounds) {
                if (r < s.weight) {
                    chosen = &s;
                    break;
                }
                r -= s.weight;
            }
            if (ev->sounds.size() > 1 && chosen->name == lastTrackPath_) continue;
            playMusicTrack(chosen->name);
            return;
        }
        playMusicTrack(ev->sounds[0].name);
    } else if (!allMusicTracks_.empty()) {
        std::uniform_int_distribution<size_t> dist(0, allMusicTracks_.size() - 1);
        const auto& t = allMusicTracks_[dist(audioRng())];
        playMusicTrack(t.relPath, t.title);
    }
}

void SoundEngine::stopMusic() {
    {
        std::lock_guard<std::mutex> lock(musicCmdMutex_);
        pendingMusicCmd_.hasNewTrack = false;
        pendingMusicCmd_.stopRequested = true;
    }
    musicActive_.store(false);
    musicCmdCv_.notify_all();
}

void SoundEngine::togglePauseMusic() {
    musicPaused_.store(!musicPaused_.load());
}

std::string SoundEngine::currentMusicTitle() const {
    if (!musicActive_.load()) return "";
    std::lock_guard<std::mutex> mlock(metaMutex_);
    return cachedMusicTitle_;
}

std::string SoundEngine::currentMusicPath() const {
    if (!musicActive_.load()) return "";
    std::lock_guard<std::mutex> mlock(metaMutex_);
    return cachedMusicPath_;
}

float SoundEngine::nowPlayingToastAlpha() const {
    if (toastTimer_ <= 0.0f) return 0.0f;
    if (toastTimer_ < 0.8f) return toastTimer_ / 0.8f;
    return 1.0f;
}

void SoundEngine::update(float dt, const glm::vec3& listenerPos, const glm::vec3& listenerForward,
                         const glm::vec3& listenerRight, MusicContext ctx, const std::string& biomeMusicEvent) {
    (void)listenerForward;
    listenerPos_ = listenerPos;
    listenerRight_ = listenerRight;

    if (toastTimer_ > 0.0f) {
        toastTimer_ = std::max(0.0f, toastTimer_ - dt);
    }

    if (musicFinishedFlag_.exchange(false)) {
        musicIdleTimer_ = (ctx == MusicContext::Menu) ? 3.0f : 12.0f;
    }

    // Switch quickly if moving between major MusicContexts (Menu, Nether, End, Overworld)
    if (ctx != lastContext_ && lastContext_ != MusicContext::Custom && ctx != MusicContext::Custom) {
        auto groupOf = [](MusicContext c) {
            if (c == MusicContext::Menu) return 0;
            if (c == MusicContext::Nether) return 1;
            if (c == MusicContext::End || c == MusicContext::EndDragon) return 2;
            return 3;
        };
        if (groupOf(lastContext_) != groupOf(ctx) || ctx == MusicContext::EndDragon) {
            playNextMusic(ctx, biomeMusicEvent);
            return;
        }
        lastContext_ = ctx;
    }

    if (!musicActive_.load() && !musicPaused_.load()) {
        musicIdleTimer_ -= dt;
        if (musicIdleTimer_ <= 0.0f) {
            playNextMusic(ctx, biomeMusicEvent);
            musicIdleTimer_ = 15.0f;
        }
    }
}

void SDLCALL SoundEngine::audioCallback(void* userdata, SDL_AudioStream* stream, int additionalAmount, int totalAmount) {
    (void)totalAmount;
    if (additionalAmount <= 0) return;
    auto* self = static_cast<SoundEngine*>(userdata);
    int frames = additionalAmount / static_cast<int>(sizeof(float) * 2);
    if (frames <= 0) return;

    size_t needed = static_cast<size_t>(frames) * 2;
    if (self->callbackScratch_.size() < needed) {
        self->callbackScratch_.resize(needed, 0.0f);
    }
    self->mixAudio(self->callbackScratch_.data(), frames);
    SDL_PutAudioStreamData(stream, self->callbackScratch_.data(), frames * static_cast<int>(sizeof(float) * 2));
}

void SoundEngine::mixAudio(float* outStereo, int frameCount) {
    std::fill(outStereo, outStereo + static_cast<size_t>(frameCount) * 2, 0.0f);

    // 1. Mix active 3D spatial sound voices
    {
        std::lock_guard<std::mutex> lock(voiceMutex_);
        for (auto& v : voices_) {
            if (!v.active || !v.pcm) continue;
            size_t totalFrames = v.pcm->samples.size() / static_cast<size_t>(v.pcm->channels);
            if (totalFrames == 0) {
                v.active = false;
                continue;
            }
            for (int f = 0; f < frameCount; ++f) {
                size_t idx0 = static_cast<size_t>(v.framePos);
                if (idx0 >= totalFrames) {
                    v.active = false;
                    break;
                }
                size_t idx1 = std::min(idx0 + 1, totalFrames - 1);
                float frac = static_cast<float>(v.framePos - static_cast<double>(idx0));

                float sL = 0.0f, sR = 0.0f;
                if (v.pcm->channels == 1) {
                    float a = v.pcm->samples[idx0];
                    float b = v.pcm->samples[idx1];
                    float s = a + (b - a) * frac;
                    sL = sR = s;
                } else {
                    float aL = v.pcm->samples[idx0 * 2 + 0];
                    float bL = v.pcm->samples[idx1 * 2 + 0];
                    float aR = v.pcm->samples[idx0 * 2 + 1];
                    float bR = v.pcm->samples[idx1 * 2 + 1];
                    sL = aL + (bL - aL) * frac;
                    sR = aR + (bR - aR) * frac;
                }

                outStereo[static_cast<size_t>(f) * 2 + 0] += sL * v.gainL;
                outStereo[static_cast<size_t>(f) * 2 + 1] += sR * v.gainR;
                v.framePos += v.step;
            }
        }
        voices_.erase(
            std::remove_if(voices_.begin(), voices_.end(), [](const ActiveVoice& v) { return !v.active; }),
            voices_.end()
        );
    }

    // 2. Mix pre-decoded, pre-resampled 48kHz stereo music from ring buffer (zero I/O on audio thread)
    if (musicActive_.load() && !musicPaused_.load()) {
        std::lock_guard<std::mutex> rlock(musicRingMutex_);
        if (ringCount_ > 0) {
            float master = config_ ? config_->masterVolume : 0.85f;
            float mus = config_ ? config_->musicVolume : 0.70f;
            float targetGain = master * mus * musicTrackVolume_;
            size_t avail = std::min<size_t>(static_cast<size_t>(frameCount), ringCount_);

            for (size_t f = 0; f < avail; ++f) {
                musicFadeGain_ = std::min(1.0f, musicFadeGain_ + (1.0f / (OUTPUT_RATE * 1.2f)));
                float g = targetGain * musicFadeGain_;
                outStereo[f * 2 + 0] += musicRingL_[ringRead_] * g;
                outStereo[f * 2 + 1] += musicRingR_[ringRead_] * g;
                ringRead_ = (ringRead_ + 1) % MUSIC_RING_CAPACITY;
            }
            ringCount_ -= avail;
        }
        if (ringCount_ == 0 && musicEofReached_) {
            musicEofReached_ = false;
            musicActive_.store(false);
            musicFinishedFlag_.store(true);
        }
    }

    // 3. Soft safety limiter with gentle headroom
    for (int i = 0; i < frameCount * 2; ++i) {
        outStereo[i] = std::tanh(outStereo[i] * 0.90f);
    }
}

} // namespace mc
