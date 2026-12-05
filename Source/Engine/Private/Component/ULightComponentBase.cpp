/**
 * @file ULightComponentBase.cpp
 * @brief 광원의 색상·밝기·표시 상태와 렌더 장면 등록을 관리합니다.
 * @ingroup Engine
 */

#include "Core/Types.h"
#include "Engine/Component/ULightComponentBase.h"
#include "Engine/UWorld.h"
#include "Engine/FSceneInterface.h"
#include "Asset/FAssetManager.h"
#include "Core/FilePath.h"
#include "Engine/FPrimitiveDrawInterface.h"
#include "Core/Math/FTransform.h"
#include "Core/Math.h"
#include "Asset/UTexture2D.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Core/Literals.h"

#include <algorithm>
#include <cmath>

using namespace Core::Literals;

namespace Engine {

    /**
     * @brief ULightComponentBase의 기본 상태를 초기화합니다.
     */
    Engine::ULightComponentBase::ULightComponentBase() = default;

    /**
     * @brief 광원을 렌더 장면에서 제거하고 아이콘 자원을 정리합니다.
     */
    Engine::ULightComponentBase::~ULightComponentBase() {
        UnregisterComponent();
    }

    /**
     * @brief 광원의 밝기 배율을 반환합니다.
     */
    float Engine::ULightComponentBase::GetIntensity() const {
        return mIntensity;
    }

    /**
     * @brief 광원의 밝기 배율을 검증하고 변경합니다.
     */
    bool Engine::ULightComponentBase::SetIntensity(float Intensity) {
        if (!std::isfinite(Intensity) || Intensity < 0.0f) {
            return false;
        }

        mIntensity = Intensity;

        SynchronizeLight();

        return true;
    }

    /**
     * @brief 광원의 RGBA 색상을 반환합니다.
     */
    const FVector4& Engine::ULightComponentBase::GetLightColor() const {
        return mLightColor;
    }

    /**
     * @brief 광원의 RGBA 색상을 검증하고 변경합니다.
     */
    bool Engine::ULightComponentBase::SetLightColor(const FVector4& Color) {
        const auto Values{Color.ToArray()};

        if (!std::all_of(Values.begin(), Values.end(), [](float Value) {
            return std::isfinite(Value) && Value >= 0.0f && Value <= 1.0f;
        })) {
            return false;
        }

        mLightColor = Color;

        SynchronizeLight();

        return true;
    }

    /**
     * @brief 현재 컴포넌트의 조명·그림자 설정으로 렌더 프록시를 생성합니다.
     */
    Engine::FLightSceneProxy Engine::ULightComponentBase::CreateLightProxy() const {
        Engine::FLightSceneProxy Proxy{};
        Proxy.mId = GetGuid();
        Proxy.mPosition = GetTransform().mLocation;
        Proxy.mDirection = GetTransform().mRotation.ForwardVector();
        Proxy.mColor = mLightColor;
        Proxy.mIntensity = mIntensity;
        Proxy.mMobility = GetMobility();
        Proxy.mVisible = IsOwnerVisible();
        Proxy.mIcon = mIcon;

        return Proxy;
    }

    bool Engine::ULightComponentBase::SetMobility(Engine::EComponentMobility Mobility) {
        if (GetMobility() == Mobility) {
            return true;
        }
        if (!Engine::USceneComponent::SetMobility(Mobility)) {
            return false;
        }

        SynchronizeLight();
        return true;
    }

    /**
     * @brief 아이콘 의존성을 갱신하고 현재 광원 프록시를 월드의 렌더 장면에 반영합니다.
     */
    void Engine::ULightComponentBase::SynchronizeLight() {
        Asset::FAssetManager* Assets{GetWorld() != nullptr ? GetWorld()->GetAssets() : nullptr};

        if (mIconAssets != Assets) {
            mIcon = nullptr;
            mFallbackIcon.reset();
            mIconAssets = Assets;
        }

        if (mIcon == nullptr && GetWorld() != nullptr) {
            ResolveIcon(Assets);
        }

        if (GetWorld() != nullptr && GetWorld()->GetScene() != nullptr) {
            GetWorld()->GetScene()->AddLight(CreateLightProxy());
        }
    }

    /**
     * @brief 월드 변환을 적용하고 렌더 장면의 광원 위치·방향을 갱신합니다.
     */
    bool Engine::ULightComponentBase::SetTransform(const FTransform& Transform) {
        if (!Engine::USceneComponent::SetTransform(Transform)) {
            return false;
        }

        SynchronizeLight();

        return true;
    }

    /**
     * @brief 월드에 등록된 광원의 상태를 렌더 장면과 동기화합니다.
     */
    void Engine::ULightComponentBase::OnRegister() {
        SynchronizeLight();
    }

    /**
     * @brief 소유 액터의 표시 여부 변경을 렌더 장면에 동기화합니다.
     */
    void Engine::ULightComponentBase::OnOwnerVisibilityChanged() {
        SynchronizeLight();
    }

    /**
     * @brief 렌더 장면의 광원 등록과 아이콘 참조를 해제하고 컴포넌트를 등록 해제합니다.
     */
    void Engine::ULightComponentBase::UnregisterComponent() {
        if (GetWorld() != nullptr && GetWorld()->GetScene() != nullptr) {
            GetWorld()->GetScene()->RemoveLight(GetGuid());
        }

        mIcon = nullptr;
        mIconAssets = nullptr;
        mFallbackIcon.reset();
        Engine::UActorComponent::UnregisterComponent();
    }

    /**
     * @brief 광원 종류에 맞는 프로젝트 아이콘 또는 대체 아이콘을 로드합니다.
     */
    void Engine::ULightComponentBase::ResolveIcon(Asset::FAssetManager* Assets) {
        const Engine::ELightType Type{CreateLightProxy().mType};
        const char* Name{Type == Engine::ELightType::Directional ? "DirectionalLight_64x.png" : Type == Engine::ELightType::Ambient ? "SkyLight_64x.png" : Type == Engine::ELightType::Spot ? "SpotLight_64x.png" : Type == Engine::ELightType::Rect ? "RectLight_64x.png" : "PointLight_64x.png"};

        if (Assets != nullptr) {
            Core::FString Error{};

            mIcon = Assets->LoadTexture(Core::FString{"/Engine/Editor/Icon/"} + Name, Error);
        }

        if (mIcon != nullptr) {
            return;
        }

        const auto Path{Core::FilePath::GetEngineContentRoot() / "Editor/Icon" / std::filesystem::path{Name}};

        auto Icon{CoreUObject::NewObject<Asset::UTexture2D>()};

        if (Icon->LoadFromFile(Path, true)) {
            mFallbackIcon = std::move(Icon);
            mIcon = mFallbackIcon.get();
        }
    }

    /**
     * @brief 광원의 방향과 선택된 광원의 반경·원뿔 보조선을 제출합니다.
     */
    void Engine::ULightComponentBase::DrawVisualization(Engine::FPrimitiveDrawInterface& Draw, bool Selected) const {
        const Engine::FLightSceneProxy Proxy{CreateLightProxy()};
        const FVector Color{mLightColor.x, mLightColor.y, mLightColor.z};
        const FVector Position{Proxy.mPosition};
        const FVector Forward{Proxy.mDirection};
        const FQuat Rotation{GetTransform().mRotation};
        const FVector Right{Rotation.RightVector()};
        const FVector Up{Rotation.UpVector()};

        if (Proxy.mType == Engine::ELightType::Directional || Proxy.mType == Engine::ELightType::Spot || Proxy.mType == Engine::ELightType::Rect) {
            const FVector End{Position + Forward * (2_m).GetBase()};

            Draw.DrawLine(Position, End, Color, true, 2.0f);
            Draw.DrawLine(End, End - Forward * (0.4_m).GetBase() + Right * (0.2_m).GetBase(), Color, true, 2.0f);
            Draw.DrawLine(End, End - Forward * (0.4_m).GetBase() - Right * (0.2_m).GetBase(), Color, true, 2.0f);
        }

        if (Selected && Proxy.mType == Engine::ELightType::Rect) {
            const FVector HalfRight{Right * (Proxy.mSourceWidth * 0.5f).GetBase()};
            const FVector HalfUp{Up * (Proxy.mSourceHeight * 0.5f).GetBase()};
            const Core::TStaticArray<FVector, 4> Corners{Position - HalfRight - HalfUp, Position + HalfRight - HalfUp, Position + HalfRight + HalfUp, Position - HalfRight + HalfUp};

            for (Index_t Index{}; Index < Corners.size(); ++Index) {
                Draw.DrawLine(Corners[Index], Corners[(Index + 1) % Corners.size()], Color, true, 2.0f);
            }

            if (Proxy.mBarnDoorAngle < 90_deg && Proxy.mBarnDoorLength > 0_m) {
                const float Length{Proxy.mBarnDoorLength.GetBase()};
                const float Extent{Core::Math::Sin(Proxy.mBarnDoorAngle) * Length};
                const FVector Depth{Forward * (Core::Math::Cos(Proxy.mBarnDoorAngle) * Length)};
                const FVector Side{Right * Extent};
                const FVector Height{Up * Extent};
                const Core::TStaticArray<FVector, 4> Edges{Corners[0] + Depth - Side - Height, Corners[1] + Depth + Side - Height, Corners[2] + Depth + Side + Height, Corners[3] + Depth - Side + Height};

                for (Index_t Index{}; Index < Edges.size(); ++Index) {
                    Draw.DrawLine(Corners[Index], Edges[Index], Color, true);
                    Draw.DrawLine(Edges[Index], Edges[(Index + 1) % Edges.size()], Color, true);
                }
            }

            return;
        }

        if (!Selected || (Proxy.mType != Engine::ELightType::Point && Proxy.mType != Engine::ELightType::Spot)) {
            return;
        }

        constexpr Uint32 Segments{64};
        const float Radius{Proxy.mAttenuationRadius.GetBase()};

        if (Proxy.mType == Engine::ELightType::Point) {
            const Core::TStaticArray<FVector, 3> Axes{{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}};

            for (Index_t Axis{}; Axis < 3; ++Axis) {
                for (Index_t Index{}; Index < Segments; ++Index) {
                    const Core::FAngle Start{1_turn * Index / Segments};
                    const Core::FAngle End{1_turn * (Index + 1) / Segments};

                    Draw.DrawLine(Position + (Axes[Axis] * Core::Math::Cos(Start) + Axes[(Axis + 1) % 3] * Core::Math::Sin(Start)) * Radius, Position + (Axes[Axis] * Core::Math::Cos(End) + Axes[(Axis + 1) % 3] * Core::Math::Sin(End)) * Radius, Color, true);
                }
            }

            return;
        }

        for (const Core::FAngle Angle : {Proxy.mOuterConeAngle, Proxy.mInnerConeAngle}) {
            const float ConeRadius{Radius * Core::Math::Sin(Angle)};
            const FVector Center{Position + Forward * (Radius * Core::Math::Cos(Angle))};
            const FVector ConeColor{Angle == Proxy.mOuterConeAngle ? Color : Color * 0.5f};

            for (Index_t Index{}; Index < Segments; ++Index) {
                const Core::FAngle Start{1_turn * Index / Segments};
                const Core::FAngle End{1_turn * (Index + 1) / Segments};
                const FVector Edge{Center + (Right * Core::Math::Cos(Start) + Up * Core::Math::Sin(Start)) * ConeRadius};

                Draw.DrawLine(Edge, Center + (Right * Core::Math::Cos(End) + Up * Core::Math::Sin(End)) * ConeRadius, ConeColor, true);

                if (Index % (Segments / 4) == 0) {
                    Draw.DrawLine(Position, Edge, ConeColor, true);
                }
            }
        }
    }

}
