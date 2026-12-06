/**
 * @file FAudioSystem.h
 * @brief miniaudio로 배경 음악과 2D·3D 효과음을 재생하는 프로세스 전역 오디오 시스템입니다.
 * @ingroup Engine
 */

#pragma once

#include "Core/Math/FQuat.h"
#include "Core/Math/FVector.h"
#include "Core/Types.h"

#include <filesystem>
#include <memory>

namespace Engine {

    class AActor;
    class UWorld;

    /**
     * @brief 효과음 하나의 재생 설정입니다.
     * @details 거리 단위는 엔진과 같은 미터입니다. MinDistance 안에서는 원래 음량이고,
     *          그 밖에서는 역거리 감쇠로 줄어들며 MaxDistance부터는 더 줄지 않습니다.
     */
    struct FSoundParams {
        float Volume{1.0f};      ///< 0 이상의 선형 음량입니다.
        float Pitch{1.0f};       ///< 1이 원래 높이(속도)입니다.
        bool Loop{false};        ///< 끝나면 처음부터 다시 재생합니다.
        float MinDistance{1.0f}; ///< 감쇠가 시작되는 거리(m)입니다.
        float MaxDistance{50.0f};///< 감쇠가 멈추는 거리(m)입니다.
        float Rolloff{1.0f};     ///< 클수록 거리에 따라 빨리 작아집니다.
    };

    /**
     * @brief miniaudio 엔진 하나를 감싸 소리를 재생하고, 월드 카메라를 리스너로 씁니다.
     * @details 첫 재생 요청 때 장치를 엽니다. 장치가 없으면 재생 요청은 0을 돌려주고 아무 일도 하지 않습니다.
     *          효과음은 재생한 월드에 묶여 있어, 월드가 끝나면 StopWorld로 함께 멈춥니다.
     *          엔진 좌표(X 앞, Y 오른쪽, Z 위)를 miniaudio 좌표(-Z 앞, X 오른쪽, Y 위)로 바꿔 넘깁니다.
     *          모든 호출은 게임 스레드에서 해야 합니다.
     */
    class FAudioSystem {
    public:
        /**
         * @brief 프로세스 전역 오디오 시스템을 반환합니다.
         */
        static FAudioSystem& Get();

        FAudioSystem(const FAudioSystem&) = delete;
        FAudioSystem& operator=(const FAudioSystem&) = delete;

        /**
         * @brief 위치 없이(귀 바로 앞에서) 효과음을 재생합니다.
         * @return 재생 핸들이며 실패하면 0입니다.
         */
        Uint64 Play2D(const std::filesystem::path& Path, const UWorld* World, const FSoundParams& Params);

        /**
         * @brief 월드의 한 지점에서 효과음을 재생합니다.
         * @return 재생 핸들이며 실패하면 0입니다.
         */
        Uint64 PlayAtLocation(const std::filesystem::path& Path, const UWorld* World, const FVector& Location, const FSoundParams& Params);

        /**
         * @brief 액터를 따라다니는 효과음을 재생합니다. 액터가 사라지면 반복 소리는 멈추고, 한 번 소리는 마지막 위치에서 끝까지 납니다.
         * @return 재생 핸들이며 실패하면 0입니다.
         */
        Uint64 PlayAttached(const std::filesystem::path& Path, const UWorld* World, AActor& Actor, const FSoundParams& Params);

        /**
         * @brief 재생 중인 효과음을 멈추고 해제합니다.
         * @return 핸들이 살아 있었으면 true입니다.
         */
        bool Stop(Uint64 Handle);

        /**
         * @brief 효과음이 아직 재생 중인지 검사합니다.
         */
        bool IsPlaying(Uint64 Handle) const;

        /**
         * @brief 재생 중인 효과음의 음량을 바꿉니다.
         */
        bool SetVolume(Uint64 Handle, float Volume);

        /**
         * @brief 재생 중인 효과음의 위치를 옮깁니다. 액터에 붙은 소리는 다음 갱신 때 다시 액터 위치로 돌아갑니다.
         */
        bool SetLocation(Uint64 Handle, const FVector& Location);

        /**
         * @brief 월드가 재생한 효과음을 모두 멈춥니다. 월드가 끝날 때 부릅니다.
         */
        void StopWorld(const UWorld* World);

        /**
         * @brief 배경 음악 하나를 스트리밍으로 재생합니다. 이미 틀어 둔 음악은 멈춥니다.
         * @details 같은 파일이 처음부터 반복 재생 중이면 다시 틀지 않고 음량만 바꿉니다(장면이 바뀌어도 곡이 이어짐).
         * @param[in] StartSeconds 이 시간(초)부터 재생합니다.
         */
        bool PlayMusic(const std::filesystem::path& Path, float Volume, bool Loop, float StartSeconds);

        /**
         * @brief 지금 재생 중인 배경 음악 파일입니다. 멈춰 있으면 빈 경로입니다.
         */
        std::filesystem::path GetMusicPath() const;

        /**
         * @brief 배경 음악 음량을 바꿉니다(0~1).
         */
        void SetMusicVolume(float Volume);
        void SetMixVolumes(float Master, float Music, float Effects);
        FVector GetMixVolumes() const;

        /**
         * @brief 배경 음악을 멈춥니다. 틀어 둔 음악이 없으면 아무 일도 하지 않습니다.
         */
        void StopMusic();

        /**
         * @brief 리스너(듣는 위치)를 엔진 좌표의 위치와 회전으로 설정합니다.
         */
        void SetListener(const FVector& Location, const FQuat& Rotation);

        /**
         * @brief 월드의 카메라로 리스너를 맞추고, 액터에 붙은 소리를 옮기고, 끝난 소리를 정리합니다.
         * @details 장치를 아직 열지 않았으면 아무 일도 하지 않습니다.
         */
        void Tick(const UWorld& World);

        /**
         * @brief 장치가 열려 있는지 반환합니다.
         */
        bool IsInitialized() const;

    private:
        FAudioSystem();
        ~FAudioSystem();

        struct FImpl;
        std::unique_ptr<FImpl> mImpl;
    };

}
