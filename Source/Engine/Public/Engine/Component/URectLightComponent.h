#pragma once

#include "Engine/Component/ULocalLightComponent.h"
#include "URectLightComponent.generated.h"

namespace Engine {

    UCLASS()
    class URectLightComponent final : public Engine::ULocalLightComponent {
        GENERATED_BODY()

    public:
        URectLightComponent();
        ~URectLightComponent() override;

    public:
        Engine::FLightSceneProxy CreateLightProxy() const override;

        Core::FLength GetSourceWidth() const;
        bool SetSourceWidth(Core::FLength Width);
        Core::FLength GetSourceHeight() const;
        bool SetSourceHeight(Core::FLength Height);

        Core::FAngle GetBarnDoorAngle() const;
        bool SetBarnDoorAngle(Core::FAngle Angle);
        Core::FLength GetBarnDoorLength() const;
        bool SetBarnDoorLength(Core::FLength Length);

        float GetSpecularScale() const;
        bool SetSpecularScale(float Scale);

    private:
        UPROPERTY(Edit, Serialize, Category = "Rect Light", Getter = GetSourceWidth, Setter = SetSourceWidth)
        Core::FLength mSourceWidth{};

        UPROPERTY(Edit, Serialize, Category = "Rect Light", Getter = GetSourceHeight, Setter = SetSourceHeight)
        Core::FLength mSourceHeight{};

        UPROPERTY(Edit, Serialize, Category = "Rect Light", Getter = GetBarnDoorAngle, Setter = SetBarnDoorAngle, Meta = (SerializeUnit = "deg"))
        Core::FAngle mBarnDoorAngle{};

        UPROPERTY(Edit, Serialize, Category = "Rect Light", Getter = GetBarnDoorLength, Setter = SetBarnDoorLength)
        Core::FLength mBarnDoorLength{};

        UPROPERTY(Edit, Serialize, Category = "Rect Light", Getter = GetSpecularScale, Setter = SetSpecularScale)
        float mSpecularScale{1.0f};
    };

}
