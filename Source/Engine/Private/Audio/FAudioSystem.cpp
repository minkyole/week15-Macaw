#include "Engine/Audio/FAudioSystem.h"

#include "Core/Log/Log.h"
#include "CoreUObject/TObjectRef.h"
#include "Engine/AActor.h"
#include "Engine/APlayerCameraManager.h"
#include "Engine/EWorldType.h"
#include "Engine/UWorld.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <unordered_map>

// miniaudio 구현은 이 파일 하나에만 넣습니다. 외부 코드라 경고는 끕니다.
#pragma warning(push, 0)
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>
#pragma warning(pop)

namespace {

    /**
     * @brief 엔진 좌표(X 앞, Y 오른쪽, Z 위)를 miniaudio 좌표(-Z 앞, X 오른쪽, Y 위)로 바꿉니다.
     */
    ma_vec3f ToAudio(const FVector& Vector) {
        return ma_vec3f{Vector.y, Vector.z, -Vector.x};
    }

    bool IsFinite(float Value) {
        return std::isfinite(Value);
    }

    /**
     * @brief miniaudio 소리를 정리하고 메모리를 돌려줍니다.
     */
    void Release(std::unique_ptr<ma_sound>& Sound) {
        if (Sound) {
            ma_sound_uninit(Sound.get());
            Sound.reset();
        }
    }

}

namespace Engine {

    struct FAudioSystem::FImpl {
        struct FSound {
            std::unique_ptr<ma_sound> Sound{};
            const UWorld* World{};
            CoreUObject::TObjectRef<AActor> Attached{};
            bool HasAttachment{};
        };

        ma_engine Device{};
        ma_sound_group mEffectsGroup{};
        ma_sound_group mMusicGroup{};
        float mMasterGain{1.0f};
        float mMusicGain{1.0f};
        float mEffectsGain{1.0f};
        bool Initialized{};
        bool InitFailed{};
        Uint64 NextHandle{1};
        std::unordered_map<Uint64, FSound> Sounds{};
        std::unique_ptr<ma_sound> Music{};
        std::filesystem::path MusicPath{};
        bool MusicLoops{};

        // 상태 기록: 몇 초마다 재생 수와 리스너 위치를 로그로 남겨, 소리가 끊길 때 원인을 볼 수 있게 합니다.
        Uint32 StartedSinceReport{};
        Uint32 FailedSinceReport{};
        FVector ListenerLocation{};
        std::chrono::steady_clock::time_point NextReport{};

        ~FImpl() {
            for (auto& Entry : Sounds) {
                Release(Entry.second.Sound);
            }
            Sounds.clear();
            Release(Music);
            if (Initialized) {
                ma_sound_group_uninit(&mMusicGroup);
                ma_sound_group_uninit(&mEffectsGroup);
                ma_engine_uninit(&Device);
            }
        }

        /**
         * @brief 처음 쓸 때 장치를 엽니다. 실패하면 다시 시도하지 않습니다.
         */
        bool EnsureInitialized() {
            if (Initialized || InitFailed) {
                return Initialized;
            }

            ma_engine_config Config{ma_engine_config_init()};
            Config.listenerCount = 1;

            if (ma_engine_init(&Config, &Device) != MA_SUCCESS) {
                InitFailed = true;
                MACAW_LOG(LogTemp, Warning, "오디오 장치를 열지 못해 소리를 끕니다.");
                return false;
            }

            const bool EffectsReady{ma_sound_group_init(&Device, 0, nullptr, &mEffectsGroup) == MA_SUCCESS};
            if (!EffectsReady || ma_sound_group_init(&Device, 0, nullptr, &mMusicGroup) != MA_SUCCESS) {
                if (EffectsReady) {
                    ma_sound_group_uninit(&mEffectsGroup);
                }
                ma_engine_uninit(&Device);
                InitFailed = true;
                MACAW_LOG(LogTemp, Warning, "오디오 믹서를 초기화하지 못했습니다.");
                return false;
            }
            ma_engine_set_volume(&Device, mMasterGain);
            ma_sound_group_set_volume(&mMusicGroup, mMusicGain);
            ma_sound_group_set_volume(&mEffectsGroup, mEffectsGain);
            Initialized = true;
            // 엔진의 위쪽(Z)은 miniaudio 좌표에서 Y입니다.
            ma_engine_listener_set_world_up(&Device, 0, 0.0f, 1.0f, 0.0f);
            return true;
        }

        /**
         * @brief 파일에서 소리 하나를 만듭니다. 짧은 효과음은 디코딩해 캐시하고, 음악은 스트리밍합니다.
         */
        std::unique_ptr<ma_sound> Load(const std::filesystem::path& Path, ma_uint32 Flags, ma_sound_group& Group) {
            if (!EnsureInitialized()) {
                return {};
            }

            auto Sound{std::make_unique<ma_sound>()};
            if (ma_sound_init_from_file_w(&Device, Path.c_str(), Flags, &Group, nullptr, Sound.get()) != MA_SUCCESS) {
                MACAW_LOG(LogTemp, Warning, "소리 파일을 열지 못했습니다: {}", std::string{reinterpret_cast<const char*>(Path.u8string().c_str())});
                return {};
            }

            return Sound;
        }

        static void Apply(ma_sound& Sound, const FSoundParams& Params) {
            ma_sound_set_volume(&Sound, std::max(Params.Volume, 0.0f));
            ma_sound_set_pitch(&Sound, Params.Pitch > 0.0f ? Params.Pitch : 1.0f);
            ma_sound_set_looping(&Sound, Params.Loop ? MA_TRUE : MA_FALSE);
            ma_sound_set_attenuation_model(&Sound, ma_attenuation_model_inverse);
            ma_sound_set_min_distance(&Sound, std::max(Params.MinDistance, 0.01f));
            ma_sound_set_max_distance(&Sound, std::max(Params.MaxDistance, Params.MinDistance));
            ma_sound_set_rolloff(&Sound, std::max(Params.Rolloff, 0.0f));
        }

        static void SetPosition(ma_sound& Sound, const FVector& Location) {
            const ma_vec3f Position{ToAudio(Location)};
            ma_sound_set_position(&Sound, Position.x, Position.y, Position.z);
        }

        Uint64 Start(std::unique_ptr<ma_sound> Sound, const UWorld* World, const AActor* Actor) {
            if (!Sound || ma_sound_start(Sound.get()) != MA_SUCCESS) {
                ++FailedSinceReport;
                return 0;
            }
            ++StartedSinceReport;

            const Uint64 Handle{NextHandle++};
            FSound Entry{};
            Entry.Sound = std::move(Sound);
            Entry.World = World;
            if (Actor != nullptr) {
                Entry.Attached = CoreUObject::MakeObjectRef(const_cast<AActor*>(Actor));
                Entry.HasAttachment = true;
            }
            Sounds.emplace(Handle, std::move(Entry));
            return Handle;
        }
    };

}

namespace Engine {

    FAudioSystem& FAudioSystem::Get() {
        static FAudioSystem Instance{};
        return Instance;
    }

    FAudioSystem::FAudioSystem()
        : mImpl{std::make_unique<FImpl>()} {
    }

    FAudioSystem::~FAudioSystem() = default;

    bool FAudioSystem::IsInitialized() const {
        return mImpl->Initialized;
    }

    Uint64 FAudioSystem::Play2D(const std::filesystem::path& Path, const UWorld* World, const FSoundParams& Params) {
        auto Sound{mImpl->Load(Path, MA_SOUND_FLAG_DECODE | MA_SOUND_FLAG_NO_SPATIALIZATION, mImpl->mEffectsGroup)};
        if (!Sound) {
            return 0;
        }
        FImpl::Apply(*Sound, Params);
        return mImpl->Start(std::move(Sound), World, nullptr);
    }

    Uint64 FAudioSystem::PlayAtLocation(const std::filesystem::path& Path, const UWorld* World, const FVector& Location, const FSoundParams& Params) {
        if (!Location.IsFinite()) {
            return 0;
        }
        auto Sound{mImpl->Load(Path, MA_SOUND_FLAG_DECODE, mImpl->mEffectsGroup)};
        if (!Sound) {
            return 0;
        }
        FImpl::Apply(*Sound, Params);
        FImpl::SetPosition(*Sound, Location);
        return mImpl->Start(std::move(Sound), World, nullptr);
    }

    Uint64 FAudioSystem::PlayAttached(const std::filesystem::path& Path, const UWorld* World, AActor& Actor, const FSoundParams& Params) {
        auto Sound{mImpl->Load(Path, MA_SOUND_FLAG_DECODE, mImpl->mEffectsGroup)};
        if (!Sound) {
            return 0;
        }
        FImpl::Apply(*Sound, Params);
        FImpl::SetPosition(*Sound, Actor.GetActorLocation());
        return mImpl->Start(std::move(Sound), World, &Actor);
    }

    bool FAudioSystem::Stop(Uint64 Handle) {
        const auto Found{mImpl->Sounds.find(Handle)};
        if (Found == mImpl->Sounds.end()) {
            return false;
        }
        Release(Found->second.Sound);
        mImpl->Sounds.erase(Found);
        return true;
    }

    bool FAudioSystem::IsPlaying(Uint64 Handle) const {
        const auto Found{mImpl->Sounds.find(Handle)};
        return Found != mImpl->Sounds.end() && Found->second.Sound && !ma_sound_at_end(Found->second.Sound.get());
    }

    bool FAudioSystem::SetVolume(Uint64 Handle, float Volume) {
        const auto Found{mImpl->Sounds.find(Handle)};
        if (Found == mImpl->Sounds.end() || !IsFinite(Volume)) {
            return false;
        }
        ma_sound_set_volume(Found->second.Sound.get(), std::max(Volume, 0.0f));
        return true;
    }

    bool FAudioSystem::SetLocation(Uint64 Handle, const FVector& Location) {
        const auto Found{mImpl->Sounds.find(Handle)};
        if (Found == mImpl->Sounds.end() || !Location.IsFinite()) {
            return false;
        }
        FImpl::SetPosition(*Found->second.Sound, Location);
        return true;
    }

    void FAudioSystem::StopWorld(const UWorld* World) {
        for (auto It{mImpl->Sounds.begin()}; It != mImpl->Sounds.end();) {
            if (It->second.World == World) {
                Release(It->second.Sound);
                It = mImpl->Sounds.erase(It);
            } else {
                ++It;
            }
        }
    }

    bool FAudioSystem::PlayMusic(const std::filesystem::path& Path, float Volume, bool Loop, float StartSeconds) {
        if (Loop && mImpl->MusicLoops && !(IsFinite(StartSeconds) && StartSeconds > 0.0f) && !GetMusicPath().empty() && GetMusicPath() == Path) {
            SetMusicVolume(Volume);
            return true;
        }
        StopMusic();

        auto Music{mImpl->Load(Path, MA_SOUND_FLAG_STREAM | MA_SOUND_FLAG_NO_SPATIALIZATION, mImpl->mMusicGroup)};
        if (!Music) {
            return false;
        }

        ma_sound_set_volume(Music.get(), std::clamp(IsFinite(Volume) ? Volume : 1.0f, 0.0f, 1.0f));
        ma_sound_set_looping(Music.get(), Loop ? MA_TRUE : MA_FALSE);
        if (IsFinite(StartSeconds) && StartSeconds > 0.0f) {
            ma_sound_seek_to_second(Music.get(), StartSeconds);
        }
        if (ma_sound_start(Music.get()) != MA_SUCCESS) {
            Release(Music);
            return false;
        }

        mImpl->Music = std::move(Music);
        mImpl->MusicPath = Path;
        mImpl->MusicLoops = Loop;
        return true;
    }

    std::filesystem::path FAudioSystem::GetMusicPath() const {
        return mImpl->Music && ma_sound_is_playing(mImpl->Music.get()) ? mImpl->MusicPath : std::filesystem::path{};
    }

    void FAudioSystem::SetMusicVolume(float Volume) {
        if (mImpl->Music && IsFinite(Volume)) {
            ma_sound_set_volume(mImpl->Music.get(), std::clamp(Volume, 0.0f, 1.0f));
        }
    }

    void FAudioSystem::SetMixVolumes(float Master, float Music, float Effects) {
        mImpl->mMasterGain = std::clamp(IsFinite(Master) ? Master : 1.0f, 0.0f, 1.0f);
        mImpl->mMusicGain = std::clamp(IsFinite(Music) ? Music : 1.0f, 0.0f, 1.0f);
        mImpl->mEffectsGain = std::clamp(IsFinite(Effects) ? Effects : 1.0f, 0.0f, 1.0f);
        if (mImpl->Initialized) {
            ma_engine_set_volume(&mImpl->Device, mImpl->mMasterGain);
            ma_sound_group_set_volume(&mImpl->mMusicGroup, mImpl->mMusicGain);
            ma_sound_group_set_volume(&mImpl->mEffectsGroup, mImpl->mEffectsGain);
        }
    }

    FVector FAudioSystem::GetMixVolumes() const {
        return {mImpl->mMasterGain, mImpl->mMusicGain, mImpl->mEffectsGain};
    }

    void FAudioSystem::StopMusic() {
        Release(mImpl->Music);
        mImpl->MusicPath.clear();
    }

    void FAudioSystem::SetListener(const FVector& Location, const FQuat& Rotation) {
        if (!mImpl->Initialized || !Location.IsFinite()) {
            return;
        }
        mImpl->ListenerLocation = Location;
        const ma_vec3f Position{ToAudio(Location)};
        const ma_vec3f Forward{ToAudio(Rotation.RotateVector(FVector{1.0f, 0.0f, 0.0f}))};
        ma_engine_listener_set_position(&mImpl->Device, 0, Position.x, Position.y, Position.z);
        ma_engine_listener_set_direction(&mImpl->Device, 0, Forward.x, Forward.y, Forward.z);
    }

    void FAudioSystem::Tick(const UWorld& World) {
        if (!mImpl->Initialized) {
            return;
        }

        // 게임·PIE 월드의 카메라가 듣는 위치입니다. 에디터 뷰포트 월드는 리스너를 바꾸지 않습니다.
        const EWorldType Type{World.GetWorldType()};
        if (Type == EWorldType::Game || Type == EWorldType::PIE) {
            if (const auto* Camera{World.GetPlayerCameraManager()}) {
                SetListener(Camera->GetCameraLocation(), Camera->GetCameraRotation());
            }
        }

        for (auto It{mImpl->Sounds.begin()}; It != mImpl->Sounds.end();) {
            auto& Entry{It->second};
            if (Entry.World != &World) {
                ++It;
                continue;
            }

            if (Entry.HasAttachment) {
                const AActor* Actor{Entry.Attached.Get()};
                if (Actor != nullptr && !Actor->IsPendingDestroy()) {
                    FImpl::SetPosition(*Entry.Sound, Actor->GetActorLocation());
                } else {
                    // 따라갈 액터가 사라졌습니다. 반복 소리는 끝나지 않으므로 멈추고, 한 번 소리는 그 자리에서 끝까지 납니다.
                    Entry.HasAttachment = false;
                    if (ma_sound_is_looping(Entry.Sound.get())) {
                        Release(Entry.Sound);
                        It = mImpl->Sounds.erase(It);
                        continue;
                    }
                }
            }

            if (ma_sound_at_end(Entry.Sound.get())) {
                Release(Entry.Sound);
                It = mImpl->Sounds.erase(It);
                continue;
            }
            ++It;
        }

        const auto Now{std::chrono::steady_clock::now()};
        if (Now >= mImpl->NextReport) {
            mImpl->NextReport = Now + std::chrono::seconds{5};
            Uint32 Playing{};
            Uint32 Audible{};
            for (const auto& Entry : mImpl->Sounds) {
                if (Entry.second.Sound && ma_sound_is_playing(Entry.second.Sound.get())) {
                    ++Playing;
                    if (ma_sound_is_spatialization_enabled(Entry.second.Sound.get()) == MA_FALSE) {
                        ++Audible;
                    } else {
                        const ma_vec3f P{ma_sound_get_position(Entry.second.Sound.get())};
                        const ma_vec3f L{ToAudio(mImpl->ListenerLocation)};
                        const float Distance{std::sqrt((P.x - L.x) * (P.x - L.x) + (P.y - L.y) * (P.y - L.y) + (P.z - L.z) * (P.z - L.z))};
                        if (Distance <= ma_sound_get_max_distance(Entry.second.Sound.get())) {
                            ++Audible;
                        }
                    }
                }
            }
            const FVector& L{mImpl->ListenerLocation};
            MACAW_LOG(LogTemp, Log, "Audio: {} sounds ({} playing, {} in range), started {}, failed {}, music {}, listener ({:.1f}, {:.1f}, {:.1f}), device {}",
                mImpl->Sounds.size(), Playing, Audible, mImpl->StartedSinceReport, mImpl->FailedSinceReport,
                mImpl->Music && ma_sound_is_playing(mImpl->Music.get()) ? "on" : "off", L.x, L.y, L.z,
                ma_device_get_state(ma_engine_get_device(&mImpl->Device)) == ma_device_state_started ? "started" : "stopped");
            mImpl->StartedSinceReport = 0;
            mImpl->FailedSinceReport = 0;
        }
    }

}
